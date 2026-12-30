/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "connectionprofiles.h"

#include "notifier.h"

#include <windows.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Networking.Connectivity.h>

#include <algorithm>

using namespace winrt::Windows::Networking::Connectivity;

namespace
{
// Interface types assigned by IANA
constexpr unsigned kEthernet = 6;
constexpr unsigned kWifi = 71;

unsigned interfaceType(const ConnectionProfile &profile)
{
    const NetworkAdapter adapter = profile.NetworkAdapter();
    return adapter ? unsigned(adapter.IanaInterfaceType()) : 0u;
}
}

ActiveConnections readActiveConnections()
{
    ActiveConnections result;
    try {
        if (const ConnectionProfile internet = NetworkInformation::GetInternetConnectionProfile()) {
            result.internet = internet.GetNetworkConnectivityLevel() == NetworkConnectivityLevel::InternetAccess;
            if (interfaceType(internet) == kEthernet) {
                result.ethernet = true;
                result.internetThroughEthernet = true;
                result.ethernetName = std::wstring(internet.ProfileName());
            }
        }
    } catch (const winrt::hresult_error &) {
    }
    try {
        for (const ConnectionProfile &profile : NetworkInformation::GetConnectionProfiles()) {
            if (!profile || profile.GetNetworkConnectivityLevel() == NetworkConnectivityLevel::None) {
                continue; // known, but not connected
            }
            const unsigned type = interfaceType(profile);
            if (type == kEthernet && !result.ethernet) {
                result.ethernet = true;
                result.ethernetName = std::wstring(profile.ProfileName());
            } else if (type == kWifi && !result.wifi) {
                result.wifi = true;
                result.wifiName = std::wstring(profile.ProfileName());
                if (const auto bars = profile.GetSignalBars()) {
                    result.wifiSignal = (std::min)(100, int(bars.Value()) * 20);
                }
            }
        }
    } catch (const winrt::hresult_error &) {
    }
    return result;
}

void watchConnections(Notifier *notifier)
{
    try {
        NetworkInformation::NetworkStatusChanged([notifier](const auto &) {
            notifier->notify();
        });
    } catch (const winrt::hresult_error &) {
        // The timer of the worker still finds the changes.
    }
}
