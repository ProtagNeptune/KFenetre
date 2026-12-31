/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-License-Identifier: GPL-2.0-or-later

    Adapted from windowsplugin/batterycontroller.cpp of the MKKrisz plasma-windows project: moved to a worker thread,
    and sleep is blocked with a power request instead of SetThreadExecutionState.
*/
#include "batteryworker.h"

#include <QTimer>

#include <windows.h>

#include <winioctl.h>

#include <powrprof.h>
#include <setupapi.h>
#include <batclass.h>

#include <vector>

namespace
{
// The power modes of Settings > System > Power. Known as "overlay schemes"; not declared in the SDK.
const GUID kEfficiency = {0x961cc777, 0x2547, 0x4f9d, {0x81, 0x74, 0x7d, 0x86, 0x18, 0x1b, 0x8a, 0x7a}};
const GUID kBalanced = {0x00000000, 0x0000, 0x0000, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}};
const GUID kPerformance = {0xded574b5, 0x45a0, 0x4f42, {0x87, 0x37, 0x46, 0x34, 0x5c, 0x09, 0xc2, 0x38}};
// "Better performance" of Windows 10, the middle position of its slider, which some PCs still report
const GUID kBetterPerformance = {0x3af9b8d9, 0x7c97, 0x431d, {0xad, 0x78, 0x34, 0xa8, 0xbf, 0xea, 0x43, 0x9f}};
// GUID_DEVICE_BATTERY
const GUID kBatteryInterface = {0x72631e54, 0x78a4, 0x11d0, {0xbc, 0xf7, 0x00, 0xaa, 0x00, 0xb7, 0xb3, 0x2a}};

using GetOverlayFunction = DWORD(WINAPI *)(GUID *);
using SetOverlayFunction = DWORD(WINAPI *)(GUID);

struct OverlayApi {
    GetOverlayFunction get = nullptr;
    SetOverlayFunction set = nullptr;

    OverlayApi()
    {
        if (const HMODULE dll = GetModuleHandleW(L"powrprof.dll")) {
            get = reinterpret_cast<GetOverlayFunction>(GetProcAddress(dll, "PowerGetEffectiveOverlayScheme"));
            set = reinterpret_cast<SetOverlayFunction>(GetProcAddress(dll, "PowerSetActiveOverlayScheme"));
        }
    }
};

const OverlayApi &overlayApi()
{
    static const OverlayApi api;
    return api;
}

// Sum of the full charge capacities in percent of the design capacities, -1 if unknown.
int batteryHealth()
{
    unsigned long long design = 0;
    unsigned long long full = 0;
    const HDEVINFO devices = SetupDiGetClassDevsW(&kBatteryInterface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devices == INVALID_HANDLE_VALUE) {
        return -1;
    }
    for (DWORD i = 0; i < 8; ++i) {
        SP_DEVICE_INTERFACE_DATA interfaceData{};
        interfaceData.cbSize = sizeof(interfaceData);
        if (!SetupDiEnumDeviceInterfaces(devices, nullptr, &kBatteryInterface, i, &interfaceData)) {
            break;
        }
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailW(devices, &interfaceData, nullptr, 0, &needed, nullptr);
        if (needed < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) {
            continue;
        }
        std::vector<char> buffer(needed);
        auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(buffer.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(devices, &interfaceData, detail, needed, nullptr, nullptr)) {
            continue;
        }
        const HANDLE battery = CreateFileW(detail->DevicePath,
                                           GENERIC_READ | GENERIC_WRITE,
                                           FILE_SHARE_READ | FILE_SHARE_WRITE,
                                           nullptr,
                                           OPEN_EXISTING,
                                           FILE_ATTRIBUTE_NORMAL,
                                           nullptr);
        if (battery == INVALID_HANDLE_VALUE) {
            continue;
        }
        BATTERY_QUERY_INFORMATION query{};
        DWORD wait = 0;
        DWORD size = 0;
        if (DeviceIoControl(battery, IOCTL_BATTERY_QUERY_TAG, &wait, sizeof(wait), &query.BatteryTag, sizeof(query.BatteryTag), &size, nullptr)
            && query.BatteryTag != 0) {
            query.InformationLevel = BatteryInformation;
            BATTERY_INFORMATION info{};
            if (DeviceIoControl(battery, IOCTL_BATTERY_QUERY_INFORMATION, &query, sizeof(query), &info, sizeof(info), &size, nullptr)
                && (info.Capabilities & BATTERY_SYSTEM_BATTERY) && !(info.Capabilities & BATTERY_IS_SHORT_TERM) && info.DesignedCapacity > 0) {
                design += info.DesignedCapacity;
                full += info.FullChargedCapacity;
            }
        }
        CloseHandle(battery);
    }
    SetupDiDestroyDeviceInfoList(devices);
    if (design == 0) {
        return -1;
    }
    return int(qMin<unsigned long long>(100, (full * 100 + design / 2) / design));
}
}

struct BatteryWorker::Private {
    BatteryState state;
    bool sent = false;
    int ticks = 0;
    int health = -1;
    HANDLE powerRequest = INVALID_HANDLE_VALUE;
};

BatteryWorker::BatteryWorker()
    : d(std::make_unique<Private>())
{
}

BatteryWorker::~BatteryWorker()
{
    if (d->powerRequest != INVALID_HANDLE_VALUE) {
        CloseHandle(d->powerRequest); // also ends the request
    }
}

void BatteryWorker::start()
{
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &BatteryWorker::refresh);
    timer->start(5000);
    refresh();
}

void BatteryWorker::publish(BatteryState state, bool force)
{
    if (!force && d->sent && state == d->state) {
        return;
    }
    d->state = state;
    d->sent = true;
    Q_EMIT stateChanged(state);
}

void BatteryWorker::refresh()
{
    SYSTEM_POWER_STATUS status{};
    if (!GetSystemPowerStatus(&status)) {
        return;
    }
    BatteryState state;
    state.keepAwake = d->state.keepAwake;
    state.hasBattery = status.BatteryFlag != 128 && status.BatteryFlag != 255;
    state.pluggedIn = status.ACLineStatus != 0; // 255 = unknown, on desktop PCs
    if (state.hasBattery) {
        state.percent = status.BatteryLifePercent <= 100 ? int(status.BatteryLifePercent) : -1;
        state.batterySaver = (status.SystemStatusFlag & 1) != 0;

        SYSTEM_BATTERY_STATE battery{};
        const bool known = CallNtPowerInformation(SystemBatteryState, nullptr, 0, &battery, sizeof(battery)) == 0;
        const LONG rate = known ? static_cast<LONG>(battery.Rate) : 0; // mW, negative while discharging
        // A paused charge (full, or a charge limit) stays plugged in without charging.
        state.charging = state.pluggedIn && ((status.BatteryFlag & 8) != 0 || rate > 0);
        if (!state.pluggedIn && status.BatteryLifeTime != DWORD(-1)) {
            state.remainingMinutes = int(status.BatteryLifeTime / 60);
        } else if (state.charging && rate > 0 && battery.MaxCapacity > battery.RemainingCapacity) {
            state.remainingMinutes = qRound(double(battery.MaxCapacity - battery.RemainingCapacity) / double(rate) * 60.0);
        }

        // Wear changes slowly: every 10 minutes is enough.
        if (d->ticks++ % 120 == 0) {
            d->health = batteryHealth();
        }
        state.health = d->health;
    } else {
        d->ticks = 0;
        d->health = -1;
    }

    const OverlayApi &api = overlayApi();
    GUID overlay{};
    if (api.get && api.set && api.get(&overlay) == ERROR_SUCCESS) {
        state.powerModeAvailable = true;
        if (IsEqualGUID(overlay, kEfficiency)) {
            state.powerMode = 0;
        } else if (IsEqualGUID(overlay, kBalanced) || IsEqualGUID(overlay, kBetterPerformance)) {
            state.powerMode = 1;
        } else if (IsEqualGUID(overlay, kPerformance)) {
            state.powerMode = 2;
        }
    }
    publish(state);
}

void BatteryWorker::setPowerMode(int mode)
{
    const OverlayApi &api = overlayApi();
    if (api.set && mode >= 0 && mode <= 2) {
        api.set(mode == 0 ? kEfficiency : mode == 1 ? kBalanced : kPerformance);
    }
    d->sent = false; // always answer, so that the widget shows the real mode even if Windows refused
    refresh();
}

void BatteryWorker::setKeepAwake(bool keepAwake)
{
    BatteryState state = d->state;
    if (keepAwake && d->powerRequest == INVALID_HANDLE_VALUE) {
        wchar_t reason[] = L"Sleep and screen locking are blocked from the KFenetre battery widget";
        REASON_CONTEXT context{};
        context.Version = POWER_REQUEST_CONTEXT_VERSION;
        context.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
        context.Reason.SimpleReasonString = reason;
        const HANDLE request = PowerCreateRequest(&context);
        if (request != nullptr && request != INVALID_HANDLE_VALUE) {
            if (PowerSetRequest(request, PowerRequestSystemRequired) && PowerSetRequest(request, PowerRequestDisplayRequired)) {
                d->powerRequest = request;
            } else {
                CloseHandle(request);
            }
        }
    } else if (!keepAwake && d->powerRequest != INVALID_HANDLE_VALUE) {
        PowerClearRequest(d->powerRequest, PowerRequestDisplayRequired);
        PowerClearRequest(d->powerRequest, PowerRequestSystemRequired);
        CloseHandle(d->powerRequest);
        d->powerRequest = INVALID_HANDLE_VALUE;
    }
    state.keepAwake = d->powerRequest != INVALID_HANDLE_VALUE;
    // Always answers, so that the switch shows the real state even if Windows refused.
    publish(state, true);
}

#include "moc_batteryworker.cpp"
