/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <string>

class Notifier;

// The active connections as Windows.Networking.Connectivity reports them, in plain C++: the C++/WinRT headers stay in
// connectionprofiles.cpp. These calls need no location permission, unlike most of the WLAN API.
struct ActiveConnections {
    bool ethernet = false;
    std::wstring ethernetName;
    bool wifi = false;
    std::wstring wifiName;
    int wifiSignal = -1; // percent, in steps of 20
    bool internetThroughEthernet = false;
    bool internet = false; // full internet access, over any connection
};

ActiveConnections readActiveConnections();

// Calls notifier->notify() whenever a connection changes. The notifier must never be deleted.
void watchConnections(Notifier *notifier);
