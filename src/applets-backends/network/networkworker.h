/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QList>
#include <QObject>
#include <QString>

#include <memory>

// A Wi-Fi network in range. Names are only kept in memory, for the list; nothing is stored or logged.
struct WifiNetwork {
    QString id;
    QString name;
    int signalStrength = 0; // percent
    bool secure = false;
    bool connected = false;
    bool saved = false; // Windows has a profile, so it can connect without asking for a password

    bool operator==(const WifiNetwork &) const = default;
};

struct NetworkState {
    enum Radio {
        NoWifi,
        WifiOn,
        WifiOff,
        WifiHardwareOff,
    };

    int wifiRadio = NoWifi;
    bool wifiConnected = false;
    bool wifiConnecting = false;
    QString wifiName;
    int wifiSignal = 0; // percent
    bool ethernetConnected = false;
    QString ethernetName;
    bool ethernetIsPrimary = false;
    bool internet = false;
    // Windows 11 only lists networks for apps that may use the location.
    bool locationDenied = false;
    QList<WifiNetwork> networks; // only up to date while the popup is open

    bool operator==(const NetworkState &) const = default;
};

/*
 * Follows the connections on its own thread. The list of Wi-Fi networks is only read, and the scan only started, while
 * the popup is open: Windows protects both with its location permission and shows when they are used.
 */
class NetworkWorker : public QObject
{
    Q_OBJECT

public:
    NetworkWorker();
    ~NetworkWorker() override;

    void start();
    void setDetailed(bool detailed);
    void setWifiEnabled(bool enabled);
    void connectTo(const QString &id);
    void disconnectWifi();
    void scheduleRefresh();

Q_SIGNALS:
    void stateChanged(const NetworkState &state);
    // Windows would need more than its saved profile; its settings page has to take over.
    void settingsNeeded();

private:
    void refresh();
    void scan();

    struct Private;
    std::unique_ptr<Private> d;
};
