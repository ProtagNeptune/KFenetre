/*
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

    Adapted from windowsnetplugin/winrtradio.cpp of the MKKrisz plasma-windows project: no debug log, every wait is
    limited.
*/
#include "winrtradio.h"

#include <windows.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Radios.h>

#include <chrono>

using namespace winrt::Windows::Devices::Radios;
using winrt::Windows::Foundation::AsyncStatus;

namespace WinRtRadio
{
namespace
{
// Waits at most 5 seconds for an asynchronous call.
template<typename Operation>
bool finished(const Operation &operation)
{
    if (operation.wait_for(std::chrono::seconds(5)) == AsyncStatus::Completed) {
        return true;
    }
    operation.Cancel();
    return false;
}

RadioKind toRadioKind(Kind kind)
{
    return kind == Kind::WiFi ? RadioKind::WiFi : RadioKind::Bluetooth;
}

// The first radio of this kind, or null. Windows' quick settings also switch only one.
Radio findRadio(Kind kind)
{
    const auto operation = Radio::GetRadiosAsync();
    if (finished(operation)) {
        for (const auto &radio : operation.GetResults()) {
            if (radio.Kind() == toRadioKind(kind)) {
                return radio;
            }
        }
    }
    return nullptr;
}
}

void initThread()
{
    // Not undone when the thread ends: C++/WinRT keeps objects in static caches that must outlive it.
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (const winrt::hresult_error &) {
        // Already initialised in another mode; the calls still work.
    }
}

State radioState(Kind kind)
{
    try {
        if (const Radio radio = findRadio(kind)) {
            switch (radio.State()) {
            case RadioState::On:
                return State::On;
            case RadioState::Off:
                return State::Off;
            case RadioState::Disabled:
                return State::HardwareOff;
            default:
                break;
            }
        }
    } catch (const winrt::hresult_error &) {
    }
    return State::Missing;
}

bool setRadioState(Kind kind, bool on)
{
    try {
        const auto access = Radio::RequestAccessAsync();
        if (!finished(access) || access.GetResults() != RadioAccessStatus::Allowed) {
            return false;
        }
        if (const Radio radio = findRadio(kind)) {
            const auto change = radio.SetStateAsync(on ? RadioState::On : RadioState::Off);
            return finished(change) && change.GetResults() == RadioAccessStatus::Allowed;
        }
    } catch (const winrt::hresult_error &) {
    }
    return false;
}
}
