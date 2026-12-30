/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "backendthread.h"
#include "networkworker.h"

#include <QAbstractListModel>
#include <QObject>
#include <QString>

#include <qqmlregistration.h>

// The Wi-Fi networks in range.
class WifiModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS

    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        SignalStrengthRole,
        SecureRole,
        ConnectedRole,
        SavedRole,
    };

    explicit WifiModel(QObject *parent = nullptr);

    int count() const;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void setNetworks(const QList<WifiNetwork> &networks);

Q_SIGNALS:
    void countChanged();

private:
    QList<WifiNetwork> m_networks;
};

// What the network widget shows. All WLAN and WinRT calls happen in NetworkWorker, on another thread.
class NetworkControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool wifiAvailable READ wifiAvailable NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool wifiEnabled READ wifiEnabled NOTIFY stateChanged FINAL)
    // False if a physical switch turned Wi-Fi off
    Q_PROPERTY(bool wifiSwitchable READ wifiSwitchable NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool wifiConnected READ wifiConnected NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool wifiConnecting READ wifiConnecting NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString wifiName READ wifiName NOTIFY stateChanged FINAL)
    Q_PROPERTY(int wifiSignal READ wifiSignal NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool ethernetConnected READ ethernetConnected NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString ethernetName READ ethernetName NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool ethernetIsPrimary READ ethernetIsPrimary NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool internet READ internet NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool locationDenied READ locationDenied NOTIFY stateChanged FINAL)
    Q_PROPERTY(WifiModel *networks READ networks CONSTANT FINAL)
    // True while the popup is open: also lists the Wi-Fi networks.
    Q_PROPERTY(bool detailed READ detailed WRITE setDetailed NOTIFY detailedChanged FINAL)

public:
    explicit NetworkControl(QObject *parent = nullptr);

    bool wifiAvailable() const;
    bool wifiEnabled() const;
    bool wifiSwitchable() const;
    bool wifiConnected() const;
    bool wifiConnecting() const;
    QString wifiName() const;
    int wifiSignal() const;
    bool ethernetConnected() const;
    QString ethernetName() const;
    bool ethernetIsPrimary() const;
    bool internet() const;
    bool locationDenied() const;
    WifiModel *networks() const;
    bool detailed() const;
    void setDetailed(bool detailed);

    Q_INVOKABLE void setWifiEnabled(bool enabled);
    Q_INVOKABLE void connectTo(const QString &id);
    Q_INVOKABLE void disconnectWifi();

Q_SIGNALS:
    void stateChanged();
    void detailedChanged();
    void settingsNeeded();

private:
    BackendThread<NetworkWorker> m_backend;
    WifiModel *const m_networks;
    NetworkState m_state;
    bool m_detailed = false;
};
