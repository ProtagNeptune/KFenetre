/*
    SPDX-FileCopyrightText: 2026 xXKuroiKenshiXx
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-only

    The WMI and DDC/CI calls are adapted from src/qml-compat/native/backend.cpp of the Plasma-in-Win11 project by
    xXKuroiKenshiXx.
*/
#include "brightnessworker.h"

#include <QHash>
#include <QStringList>
#include <QTimer>

#include <windows.h>

#include <objbase.h>
#include <oleauto.h>
#include <wbemidl.h>

#include <physicalmonitorenumerationapi.h>
#include <highlevelmonitorconfigurationapi.h>
#include <wrl/client.h>

#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
const QString kInternalId = QStringLiteral("internal");

// A BSTR that frees itself.
class Bstr
{
public:
    explicit Bstr(const wchar_t *text)
        : m_text(SysAllocString(text))
    {
    }
    ~Bstr()
    {
        SysFreeString(m_text);
    }
    Bstr(const Bstr &) = delete;
    Bstr &operator=(const Bstr &) = delete;
    operator BSTR() const
    {
        return m_text;
    }

private:
    BSTR m_text;
};

ComPtr<IWbemServices> openWmi()
{
    ComPtr<IWbemLocator> locator;
    ComPtr<IWbemServices> services;
    if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&locator)))) {
        return services;
    }
    const Bstr path(L"ROOT\\WMI");
    if (FAILED(locator->ConnectServer(path, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &services)) || !services) {
        services.Reset();
        return services;
    }
    CoSetProxyBlanket(services.Get(),
                      RPC_C_AUTHN_WINNT,
                      RPC_C_AUTHZ_NONE,
                      nullptr,
                      RPC_C_AUTHN_LEVEL_CALL,
                      RPC_C_IMP_LEVEL_IMPERSONATE,
                      nullptr,
                      EOAC_NONE);
    return services;
}

// The first object of a WMI class, or null (a PC without a built-in screen has none).
ComPtr<IWbemClassObject> firstObject(IWbemServices *wmi, const wchar_t *queryText)
{
    ComPtr<IWbemClassObject> object;
    ComPtr<IEnumWbemClassObject> rows;
    const Bstr language(L"WQL");
    const Bstr query(queryText);
    if (FAILED(wmi->ExecQuery(language, query, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &rows)) || !rows) {
        return object;
    }
    ULONG count = 0;
    if (rows->Next(3000, 1, &object, &count) != S_OK || count != 1) {
        object.Reset();
    }
    return object;
}

// The brightness of the built-in screen in percent, -1 without one.
int readInternal(IWbemServices *wmi)
{
    const ComPtr<IWbemClassObject> object = firstObject(wmi, L"SELECT * FROM WmiMonitorBrightness WHERE Active = TRUE");
    if (!object) {
        return -1;
    }
    int percent = -1;
    VARIANT value;
    VariantInit(&value);
    if (SUCCEEDED(object->Get(L"CurrentBrightness", 0, &value, nullptr, nullptr)) && value.vt == VT_UI1) {
        percent = qMin(100, int(value.bVal));
    }
    VariantClear(&value);
    return percent;
}

void writeInternal(IWbemServices *wmi, int percent)
{
    const ComPtr<IWbemClassObject> object = firstObject(wmi, L"SELECT * FROM WmiMonitorBrightnessMethods WHERE Active = TRUE");
    if (!object) {
        return;
    }
    VARIANT path;
    VariantInit(&path);
    if (SUCCEEDED(object->Get(L"__PATH", 0, &path, nullptr, nullptr)) && path.vt == VT_BSTR) {
        const Bstr className(L"WmiMonitorBrightnessMethods");
        const Bstr method(L"WmiSetBrightness");
        ComPtr<IWbemClassObject> definition;
        ComPtr<IWbemClassObject> signature;
        ComPtr<IWbemClassObject> arguments;
        if (SUCCEEDED(wmi->GetObject(className, 0, nullptr, &definition, nullptr)) && definition
            && SUCCEEDED(definition->GetMethod(method, 0, &signature, nullptr)) && signature
            && SUCCEEDED(signature->SpawnInstance(0, &arguments)) && arguments) {
            VARIANT timeout;
            VariantInit(&timeout);
            timeout.vt = VT_I4;
            timeout.lVal = 0;
            VARIANT level;
            VariantInit(&level);
            level.vt = VT_UI1;
            level.bVal = BYTE(percent);
            arguments->Put(L"Timeout", 0, &timeout, 0);
            arguments->Put(L"Brightness", 0, &level, 0);
            wmi->ExecMethod(path.bstrVal, method, 0, nullptr, arguments.Get(), nullptr, nullptr);
        }
    }
    VariantClear(&path);
}

// What Windows knows about the screens behind one desktop area ("\\.\DISPLAY1"); several when they are duplicated.
struct ScreenInfo {
    QStringList names;
    bool internal = false;
};

QHash<QString, ScreenInfo> readScreenInfo()
{
    QHash<QString, ScreenInfo> result;
    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || pathCount == 0) {
        return result;
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS) {
        return result;
    }
    for (UINT32 i = 0; i < pathCount; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = paths[i].sourceInfo.adapterId;
        source.header.id = paths[i].sourceInfo.id;
        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        target.header.size = sizeof(target);
        target.header.adapterId = paths[i].targetInfo.adapterId;
        target.header.id = paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS) {
            continue;
        }
        ScreenInfo &info = result[QString::fromWCharArray(source.viewGdiDeviceName)];
        switch (target.outputTechnology) {
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL:
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS:
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED:
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_UDI_EMBEDDED:
            info.internal = true;
            break;
        default:
            info.names.append(QString::fromWCharArray(target.monitorFriendlyDeviceName));
            break;
        }
    }
    return result;
}

BOOL CALLBACK collectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM data)
{
    reinterpret_cast<std::vector<HMONITOR> *>(data)->push_back(monitor);
    return TRUE;
}

struct ExternalMonitor {
    HANDLE handle = nullptr;
    DWORD minimum = 0;
    DWORD maximum = 100;
};
}

struct BrightnessWorker::Private {
    bool comReady = false;
    QTimer *refreshTimer = nullptr;
    QTimer *flushTimer = nullptr;
    ComPtr<IWbemServices> wmi;
    QHash<QString, ExternalMonitor> monitors;
    QHash<QString, int> pending;

    void closeMonitors();
    void readExternal(QList<BrightnessEntry> &displays);
};

void BrightnessWorker::Private::closeMonitors()
{
    for (const ExternalMonitor &monitor : std::as_const(monitors)) {
        DestroyPhysicalMonitor(monitor.handle);
    }
    monitors.clear();
}

void BrightnessWorker::Private::readExternal(QList<BrightnessEntry> &displays)
{
    closeMonitors();
    const QHash<QString, ScreenInfo> screens = readScreenInfo();
    std::vector<HMONITOR> areas;
    EnumDisplayMonitors(nullptr, nullptr, collectMonitor, reinterpret_cast<LPARAM>(&areas));
    for (const HMONITOR area : areas) {
        MONITORINFOEXW areaInfo{};
        areaInfo.cbSize = sizeof(areaInfo);
        if (!GetMonitorInfoW(area, &areaInfo)) {
            continue;
        }
        const QString device = QString::fromWCharArray(areaInfo.szDevice);
        const ScreenInfo screen = screens.value(device);
        if (screen.internal && screen.names.isEmpty()) {
            continue; // laptop panels have no DDC/CI, and asking takes long
        }
        DWORD count = 0;
        if (!GetNumberOfPhysicalMonitorsFromHMONITOR(area, &count) || count == 0) {
            continue;
        }
        std::vector<PHYSICAL_MONITOR> physical(count);
        if (!GetPhysicalMonitorsFromHMONITOR(area, count, physical.data())) {
            continue;
        }
        for (DWORD i = 0; i < count; ++i) {
            const HANDLE handle = physical[i].hPhysicalMonitor;
            DWORD minimum = 0;
            DWORD current = 0;
            DWORD maximum = 0;
            bool answered = GetMonitorBrightness(handle, &minimum, &current, &maximum) != FALSE;
            if (!answered) {
                // DDC/CI messages do get lost now and then.
                Sleep(60);
                answered = GetMonitorBrightness(handle, &minimum, &current, &maximum) != FALSE;
            }
            if (!answered || maximum <= minimum) {
                DestroyPhysicalMonitor(handle);
                continue;
            }
            BrightnessEntry entry;
            entry.id = device + QLatin1Char('#') + QString::number(i);
            // With duplicated screens, nothing tells which name belongs to which handle.
            if (count == 1 && screen.names.size() == 1) {
                entry.name = screen.names.first();
            }
            if (entry.name.isEmpty()) {
                entry.name = QString::fromWCharArray(physical[i].szPhysicalMonitorDescription);
            }
            entry.percent = qBound(0, qRound(double(current - minimum) * 100.0 / double(maximum - minimum)), 100);
            monitors.insert(entry.id, ExternalMonitor{handle, minimum, maximum});
            displays.append(entry);
        }
    }
}

BrightnessWorker::BrightnessWorker()
    : d(std::make_unique<Private>())
{
}

BrightnessWorker::~BrightnessWorker()
{
    d->closeMonitors();
    d->wmi.Reset();
    if (d->comReady) {
        CoUninitialize();
    }
}

void BrightnessWorker::start()
{
    d->comReady = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    d->refreshTimer = new QTimer(this);
    d->refreshTimer->setSingleShot(true);
    connect(d->refreshTimer, &QTimer::timeout, this, &BrightnessWorker::refresh);
    d->flushTimer = new QTimer(this);
    d->flushTimer->setSingleShot(true);
    d->flushTimer->setInterval(50);
    connect(d->flushTimer, &QTimer::timeout, this, &BrightnessWorker::flush);
    // Not during the start of Plasma
    scheduleRefresh(3000);
}

void BrightnessWorker::scheduleRefresh(int milliseconds)
{
    d->refreshTimer->start(milliseconds);
}

void BrightnessWorker::refresh()
{
    if (!d->pending.isEmpty()) {
        scheduleRefresh(500); // first set what the user asked for
        return;
    }
    QList<BrightnessEntry> displays;
    if (!d->wmi) {
        d->wmi = openWmi();
    }
    if (d->wmi) {
        const int percent = readInternal(d->wmi.Get());
        if (percent >= 0) {
            BrightnessEntry entry;
            entry.id = kInternalId;
            entry.percent = percent;
            entry.internal = true;
            displays.append(entry);
        } else {
            d->wmi.Reset(); // no built-in screen, or the service was restarted: connect again next time
        }
    }
    d->readExternal(displays);
    Q_EMIT displaysChanged(displays);
}

void BrightnessWorker::setPercent(const QString &id, int percent)
{
    // A slider sends far more values than a monitor can take: only the latest one per screen counts.
    d->pending.insert(id, qBound(0, percent, 100));
    if (!d->flushTimer->isActive()) {
        d->flushTimer->start();
    }
}

void BrightnessWorker::flush()
{
    const QHash<QString, int> wanted = d->pending;
    d->pending.clear();
    for (auto it = wanted.cbegin(); it != wanted.cend(); ++it) {
        if (it.key() == kInternalId) {
            if (d->wmi) {
                writeInternal(d->wmi.Get(), it.value());
            }
            continue;
        }
        const auto monitor = d->monitors.constFind(it.key());
        if (monitor == d->monitors.constEnd()) {
            continue;
        }
        const DWORD range = monitor->maximum - monitor->minimum;
        const DWORD value = monitor->minimum + DWORD(qRound(double(range) * it.value() / 100.0));
        if (!SetMonitorBrightness(monitor->handle, value)) {
            scheduleRefresh(1000); // the handle may be out of date, for example after standby
        }
    }
}

#include "moc_brightnessworker.cpp"
