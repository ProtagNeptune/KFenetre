/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "networkcontrol.h"

WifiModel::WifiModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int WifiModel::count() const
{
    return int(m_networks.size());
}

int WifiModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant WifiModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) {
        return {};
    }
    const WifiNetwork &network = m_networks.at(index.row());
    switch (role) {
    case IdRole:
        return network.id;
    case Qt::DisplayRole:
    case NameRole:
        return network.name;
    case SignalStrengthRole:
        return network.signalStrength;
    case SecureRole:
        return network.secure;
    case ConnectedRole:
        return network.connected;
    case SavedRole:
        return network.saved;
    default:
        return {};
    }
}

QHash<int, QByteArray> WifiModel::roleNames() const
{
    return {
        {IdRole, QByteArrayLiteral("networkId")},
        {NameRole, QByteArrayLiteral("name")},
        {SignalStrengthRole, QByteArrayLiteral("signalStrength")},
        {SecureRole, QByteArrayLiteral("secure")},
        {ConnectedRole, QByteArrayLiteral("connected")},
        {SavedRole, QByteArrayLiteral("saved")},
    };
}

void WifiModel::setNetworks(const QList<WifiNetwork> &networks)
{
    bool sameRows = networks.size() == m_networks.size();
    for (qsizetype i = 0; sameRows && i < networks.size(); ++i) {
        sameRows = networks.at(i).id == m_networks.at(i).id;
    }
    if (sameRows) {
        for (int i = 0; i < count(); ++i) {
            if (!(networks.at(i) == m_networks.at(i))) {
                m_networks[i] = networks.at(i);
                Q_EMIT dataChanged(index(i), index(i));
            }
        }
        return;
    }
    const int oldCount = count();
    beginResetModel();
    m_networks = networks;
    endResetModel();
    if (oldCount != count()) {
        Q_EMIT countChanged();
    }
}

NetworkControl::NetworkControl(QObject *parent)
    : QObject(parent)
    , m_backend(QStringLiteral("kfenetre-network"))
    , m_networks(new WifiModel(this))
{
    connect(m_backend.worker(), &NetworkWorker::stateChanged, this, [this](const NetworkState &state) {
        m_state = state;
        m_networks->setNetworks(state.networks);
        Q_EMIT stateChanged();
    });
    connect(m_backend.worker(), &NetworkWorker::settingsNeeded, this, &NetworkControl::settingsNeeded);
    m_backend.start();
}

bool NetworkControl::wifiAvailable() const
{
    return m_state.wifiRadio != NetworkState::NoWifi;
}

bool NetworkControl::wifiEnabled() const
{
    return m_state.wifiRadio == NetworkState::WifiOn;
}

bool NetworkControl::wifiSwitchable() const
{
    return m_state.wifiRadio == NetworkState::WifiOn || m_state.wifiRadio == NetworkState::WifiOff;
}

bool NetworkControl::wifiConnected() const
{
    return m_state.wifiConnected;
}

bool NetworkControl::wifiConnecting() const
{
    return m_state.wifiConnecting;
}

QString NetworkControl::wifiName() const
{
    return m_state.wifiName;
}

int NetworkControl::wifiSignal() const
{
    return m_state.wifiSignal;
}

bool NetworkControl::ethernetConnected() const
{
    return m_state.ethernetConnected;
}

QString NetworkControl::ethernetName() const
{
    return m_state.ethernetName;
}

bool NetworkControl::ethernetIsPrimary() const
{
    return m_state.ethernetIsPrimary;
}

bool NetworkControl::internet() const
{
    return m_state.internet;
}

bool NetworkControl::locationDenied() const
{
    return m_state.locationDenied;
}

WifiModel *NetworkControl::networks() const
{
    return m_networks;
}

bool NetworkControl::detailed() const
{
    return m_detailed;
}

void NetworkControl::setDetailed(bool detailed)
{
    if (m_detailed == detailed) {
        return;
    }
    m_detailed = detailed;
    m_backend.post([detailed](NetworkWorker *worker) {
        worker->setDetailed(detailed);
    });
    Q_EMIT detailedChanged();
}

void NetworkControl::setWifiEnabled(bool enabled)
{
    // Shown at once; the worker reports the real state when Windows has finished.
    m_state.wifiRadio = enabled ? NetworkState::WifiOn : NetworkState::WifiOff;
    Q_EMIT stateChanged();
    m_backend.post([enabled](NetworkWorker *worker) {
        worker->setWifiEnabled(enabled);
    });
}

void NetworkControl::connectTo(const QString &id)
{
    m_backend.post([id](NetworkWorker *worker) {
        worker->connectTo(id);
    });
}

void NetworkControl::disconnectWifi()
{
    m_backend.post([](NetworkWorker *worker) {
        worker->disconnectWifi();
    });
}

#include "moc_networkcontrol.cpp"
