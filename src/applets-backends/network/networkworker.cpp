/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-License-Identifier: GPL-2.0-or-later

    Reading and switching the Wi-Fi radio is adapted from windowsnetplugin/winrtradio.cpp of the MKKrisz plasma-windows
    project.
*/
#include "networkworker.h"

#include "connectionprofiles.h"
#include "notifier.h"
#include "winrtradio.h"

#include <QByteArray>
#include <QHash>
#include <QTimer>

#include <windows.h>

#include <wlanapi.h>

#include <algorithm>
#include <string>
#include <vector>

namespace
{
void WINAPI onWlanNotification(PWLAN_NOTIFICATION_DATA, PVOID context)
{
    static_cast<Notifier *>(context)->notify();
}

struct Interface {
    GUID guid{};
    WLAN_INTERFACE_STATE state = wlan_interface_state_not_ready;
};

int radioState(HANDLE wlan, const GUID &guid)
{
    DWORD size = 0;
    void *data = nullptr;
    if (WlanQueryInterface(wlan, &guid, wlan_intf_opcode_radio_state, nullptr, &size, &data, nullptr) != ERROR_SUCCESS || !data) {
        return NetworkState::WifiOn; // the adapter is there but does not tell
    }
    int result = NetworkState::WifiHardwareOff;
    const auto *radio = static_cast<const WLAN_RADIO_STATE *>(data);
    for (DWORD i = 0; i < radio->dwNumberOfPhys && i < WLAN_MAX_PHY_INDEX; ++i) {
        const WLAN_PHY_RADIO_STATE &phy = radio->PhyRadioState[i];
        if (phy.dot11HardwareRadioState == dot11_radio_state_off) {
            continue;
        }
        if (phy.dot11SoftwareRadioState == dot11_radio_state_off) {
            result = NetworkState::WifiOff;
        } else {
            result = NetworkState::WifiOn;
            break;
        }
    }
    WlanFreeMemory(data);
    return result;
}

// Fallback for PCs on which Windows.Devices.Radios refuses.
void setSoftwareRadio(HANDLE wlan, const GUID &guid, bool on)
{
    DWORD count = 1;
    DWORD size = 0;
    void *data = nullptr;
    if (WlanQueryInterface(wlan, &guid, wlan_intf_opcode_radio_state, nullptr, &size, &data, nullptr) == ERROR_SUCCESS && data) {
        count = static_cast<const WLAN_RADIO_STATE *>(data)->dwNumberOfPhys;
        WlanFreeMemory(data);
    }
    for (DWORD i = 0; i < count && i < WLAN_MAX_PHY_INDEX; ++i) {
        WLAN_PHY_RADIO_STATE state{};
        state.dwPhyIndex = i;
        state.dot11SoftwareRadioState = on ? dot11_radio_state_on : dot11_radio_state_off;
        WlanSetInterface(wlan, &guid, wlan_intf_opcode_radio_state, sizeof(state), &state, nullptr);
    }
}
}

struct NetworkWorker::Private {
    struct Target {
        GUID guid{};
        std::wstring profile;
    };

    HANDLE wlan = nullptr;
    bool detailed = false;
    bool sent = false;
    QTimer *poll = nullptr;
    QTimer *kick = nullptr;
    QTimer *scanTimer = nullptr;
    // Never deleted: Windows may still deliver a notification after the worker is gone.
    Notifier *notifier = nullptr;
    QHash<QString, Target> targets;
    NetworkState state;

    std::vector<Interface> interfaces();
    void readNetworks(const std::vector<Interface> &adapters, NetworkState &fresh);
};

std::vector<Interface> NetworkWorker::Private::interfaces()
{
    std::vector<Interface> result;
    if (!wlan) {
        // Fails without the WLAN service (no Wi-Fi hardware); tried again on every pass.
        DWORD version = 0;
        if (WlanOpenHandle(2, nullptr, &version, &wlan) != ERROR_SUCCESS) {
            wlan = nullptr;
            return result;
        }
        WlanRegisterNotification(wlan, WLAN_NOTIFICATION_SOURCE_ACM, TRUE, onWlanNotification, notifier, nullptr, nullptr);
    }
    PWLAN_INTERFACE_INFO_LIST list = nullptr;
    if (WlanEnumInterfaces(wlan, nullptr, &list) != ERROR_SUCCESS || !list) {
        // The service was stopped or restarted: this handle is of no use any more.
        WlanCloseHandle(wlan, nullptr);
        wlan = nullptr;
        return result;
    }
    for (DWORD i = 0; i < list->dwNumberOfItems; ++i) {
        result.push_back({list->InterfaceInfo[i].InterfaceGuid, list->InterfaceInfo[i].isState});
    }
    WlanFreeMemory(list);
    return result;
}

void NetworkWorker::Private::readNetworks(const std::vector<Interface> &adapters, NetworkState &fresh)
{
    targets.clear();
    QHash<QString, WifiNetwork> found;
    for (const Interface &adapter : adapters) {
        PWLAN_AVAILABLE_NETWORK_LIST list = nullptr;
        const DWORD error = WlanGetAvailableNetworkList(wlan, &adapter.guid, 0, nullptr, &list);
        if (error == ERROR_ACCESS_DENIED) {
            fresh.locationDenied = true;
        }
        if (error != ERROR_SUCCESS || !list) {
            continue;
        }
        for (DWORD i = 0; i < list->dwNumberOfItems; ++i) {
            const WLAN_AVAILABLE_NETWORK &item = list->Network[i];
            const int length = int(std::min<ULONG>(item.dot11Ssid.uSSIDLength, DOT11_SSID_MAX_LENGTH));
            const QByteArray ssid(reinterpret_cast<const char *>(item.dot11Ssid.ucSSID), length);
            if (ssid.isEmpty()) {
                continue; // hidden
            }
            WifiNetwork network;
            network.id = QString::fromLatin1(ssid.toHex());
            network.name = QString::fromUtf8(ssid);
            network.signalStrength = int(item.wlanSignalQuality);
            network.secure = item.bSecurityEnabled != FALSE;
            network.connected = (item.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED) != 0;
            network.saved = (item.dwFlags & WLAN_AVAILABLE_NETWORK_HAS_PROFILE) != 0 && item.strProfileName[0] != L'\0';

            // Windows lists a network once per profile and once without: keep the most useful entry.
            const auto known = found.constFind(network.id);
            if (known != found.constEnd() && (known->connected || (known->saved && !network.connected))) {
                continue;
            }
            found.insert(network.id, network);
            if (network.saved) {
                targets.insert(network.id, Target{adapter.guid, std::wstring(item.strProfileName)});
            }
        }
        WlanFreeMemory(list);
    }
    fresh.networks = found.values();
    // Not by signal: rows that change places while one is about to be clicked are worse.
    std::sort(fresh.networks.begin(), fresh.networks.end(), [](const WifiNetwork &a, const WifiNetwork &b) {
        if (a.connected != b.connected) {
            return a.connected;
        }
        if (a.saved != b.saved) {
            return a.saved;
        }
        const int order = a.name.compare(b.name, Qt::CaseInsensitive);
        return order != 0 ? order < 0 : a.id < b.id;
    });
}

NetworkWorker::NetworkWorker()
    : d(std::make_unique<Private>())
{
}

NetworkWorker::~NetworkWorker()
{
    if (d->notifier) {
        d->notifier->detach();
    }
    if (d->wlan) {
        WlanCloseHandle(d->wlan, nullptr); // also ends the notifications
    }
}

void NetworkWorker::start()
{
    WinRtRadio::initThread();
    d->notifier = new Notifier([this] {
        QMetaObject::invokeMethod(this, &NetworkWorker::scheduleRefresh, Qt::QueuedConnection);
    });
    d->kick = new QTimer(this);
    d->kick->setSingleShot(true);
    d->kick->setInterval(250);
    connect(d->kick, &QTimer::timeout, this, &NetworkWorker::refresh);
    d->scanTimer = new QTimer(this);
    d->scanTimer->setInterval(15000);
    connect(d->scanTimer, &QTimer::timeout, this, &NetworkWorker::scan);
    d->poll = new QTimer(this);
    connect(d->poll, &QTimer::timeout, this, &NetworkWorker::refresh);
    d->poll->start(10000);
    watchConnections(d->notifier);
    refresh();
}

void NetworkWorker::scheduleRefresh()
{
    if (!d->kick->isActive()) {
        d->kick->start();
    }
}

void NetworkWorker::setDetailed(bool detailed)
{
    d->detailed = detailed;
    d->poll->start(detailed ? 3000 : 10000);
    if (detailed) {
        d->scanTimer->start();
        refresh();
        scan();
    } else {
        d->scanTimer->stop();
    }
}

void NetworkWorker::scan()
{
    const std::vector<Interface> adapters = d->interfaces();
    for (const Interface &adapter : adapters) {
        WlanScan(d->wlan, &adapter.guid, nullptr, nullptr, nullptr);
    }
}

void NetworkWorker::refresh()
{
    NetworkState fresh;
    const std::vector<Interface> adapters = d->interfaces();
    for (const Interface &adapter : adapters) {
        const int radio = radioState(d->wlan, adapter.guid);
        if (fresh.wifiRadio == NetworkState::NoWifi || radio == NetworkState::WifiOn) {
            fresh.wifiRadio = radio;
        }
        switch (adapter.state) {
        case wlan_interface_state_connected:
            fresh.wifiConnected = true;
            break;
        case wlan_interface_state_associating:
        case wlan_interface_state_discovering:
        case wlan_interface_state_authenticating:
            fresh.wifiConnecting = true;
            break;
        default:
            break;
        }
    }

    const ActiveConnections active = readActiveConnections();
    if (fresh.wifiConnected) {
        fresh.wifiName = QString::fromStdWString(active.wifiName);
        fresh.wifiSignal = qMax(0, active.wifiSignal);
    }
    fresh.ethernetConnected = active.ethernet;
    fresh.ethernetName = QString::fromStdWString(active.ethernetName);
    fresh.ethernetIsPrimary = active.ethernet && (active.internetThroughEthernet || !fresh.wifiConnected);
    fresh.internet = active.internet;

    if (d->detailed && fresh.wifiRadio == NetworkState::WifiOn) {
        d->readNetworks(adapters, fresh);
    } else if (!d->detailed) {
        fresh.networks = d->state.networks;
        fresh.locationDenied = d->state.locationDenied;
    }
    if (d->sent && fresh == d->state) {
        return;
    }
    d->state = fresh;
    d->sent = true;
    Q_EMIT stateChanged(fresh);
}

void NetworkWorker::setWifiEnabled(bool enabled)
{
    if (!WinRtRadio::setRadioState(WinRtRadio::Kind::WiFi, enabled)) {
        const std::vector<Interface> adapters = d->interfaces();
        for (const Interface &adapter : adapters) {
            setSoftwareRadio(d->wlan, adapter.guid, enabled);
        }
    }
    d->sent = false; // always answer, so that the switch shows the real state even if Windows refused
    refresh();
    if (enabled && d->detailed) {
        scan();
    }
}

void NetworkWorker::connectTo(const QString &id)
{
    const auto target = d->targets.constFind(id);
    if (!d->wlan || target == d->targets.constEnd()) {
        Q_EMIT settingsNeeded();
        return;
    }
    WLAN_CONNECTION_PARAMETERS parameters{};
    parameters.wlanConnectionMode = wlan_connection_mode_profile;
    parameters.strProfile = target->profile.c_str();
    parameters.dot11BssType = dot11_BSS_type_any;
    if (WlanConnect(d->wlan, &target->guid, &parameters, nullptr) != ERROR_SUCCESS) {
        Q_EMIT settingsNeeded();
    }
    scheduleRefresh();
}

void NetworkWorker::disconnectWifi()
{
    const std::vector<Interface> adapters = d->interfaces();
    for (const Interface &adapter : adapters) {
        if (adapter.state == wlan_interface_state_connected) {
            WlanDisconnect(d->wlan, &adapter.guid, nullptr);
        }
    }
    scheduleRefresh();
}

#include "moc_networkworker.cpp"
