/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "bluetoothcontrol.h"

BluetoothModel::BluetoothModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int BluetoothModel::count() const
{
    return int(m_devices.size());
}

int BluetoothModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant BluetoothModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) {
        return {};
    }
    const BluetoothEntry &device = m_devices.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return device.name;
    case TypeRole:
        return device.type;
    case IconRole:
        return device.icon;
    case ConnectedRole:
        return device.connected;
    default:
        return {};
    }
}

QHash<int, QByteArray> BluetoothModel::roleNames() const
{
    return {
        {NameRole, QByteArrayLiteral("name")},
        {TypeRole, QByteArrayLiteral("deviceType")},
        {IconRole, QByteArrayLiteral("iconName")},
        {ConnectedRole, QByteArrayLiteral("connected")},
    };
}

void BluetoothModel::setDevices(const QList<BluetoothEntry> &devices)
{
    if (devices == m_devices) {
        return;
    }
    const int oldCount = count();
    beginResetModel();
    m_devices = devices;
    endResetModel();
    if (oldCount != count()) {
        Q_EMIT countChanged();
    }
}

BluetoothControl::BluetoothControl(QObject *parent)
    : QObject(parent)
    , m_backend(QStringLiteral("kfenetre-bluetooth"))
    , m_devices(new BluetoothModel(this))
{
    connect(m_backend.worker(), &BluetoothWorker::stateChanged, this, [this](const BluetoothState &state) {
        m_state = state;
        m_devices->setDevices(state.devices);
        Q_EMIT stateChanged();
    });
    m_backend.start();
}

bool BluetoothControl::available() const
{
    return m_state.available;
}

bool BluetoothControl::enabled() const
{
    return m_state.enabled;
}

bool BluetoothControl::switchable() const
{
    return m_state.switchable;
}

QStringList BluetoothControl::connectedNames() const
{
    QStringList names;
    for (const BluetoothEntry &device : m_state.devices) {
        if (device.connected) {
            names.append(device.name);
        }
    }
    return names;
}

BluetoothModel *BluetoothControl::devices() const
{
    return m_devices;
}

bool BluetoothControl::detailed() const
{
    return m_detailed;
}

void BluetoothControl::setDetailed(bool detailed)
{
    if (m_detailed == detailed) {
        return;
    }
    m_detailed = detailed;
    m_backend.post([detailed](BluetoothWorker *worker) {
        worker->setDetailed(detailed);
    });
    Q_EMIT detailedChanged();
}

void BluetoothControl::setEnabled(bool enabled)
{
    if (!m_state.switchable) {
        return;
    }
    // Shown at once; the worker reports the real state when Windows has finished.
    m_state.enabled = enabled;
    Q_EMIT stateChanged();
    m_backend.post([enabled](BluetoothWorker *worker) {
        worker->setEnabled(enabled);
    });
}

#include "moc_bluetoothcontrol.cpp"
