/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "backendthread.h"
#include "bluetoothworker.h"

#include <QAbstractListModel>
#include <QObject>
#include <QString>
#include <QStringList>

#include <qqmlregistration.h>

// The paired devices.
class BluetoothModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS

    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        TypeRole,
        IconRole,
        ConnectedRole,
    };

    explicit BluetoothModel(QObject *parent = nullptr);

    int count() const;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void setDevices(const QList<BluetoothEntry> &devices);

Q_SIGNALS:
    void countChanged();

private:
    QList<BluetoothEntry> m_devices;
};

// What the Bluetooth widget shows. All WinRT calls happen in BluetoothWorker, on another thread.
class BluetoothControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool available READ available NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool enabled READ enabled NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool switchable READ switchable NOTIFY stateChanged FINAL)
    Q_PROPERTY(QStringList connectedNames READ connectedNames NOTIFY stateChanged FINAL)
    Q_PROPERTY(BluetoothModel *devices READ devices CONSTANT FINAL)
    // True while the popup is open: reads the devices more often.
    Q_PROPERTY(bool detailed READ detailed WRITE setDetailed NOTIFY detailedChanged FINAL)

public:
    explicit BluetoothControl(QObject *parent = nullptr);

    bool available() const;
    bool enabled() const;
    bool switchable() const;
    QStringList connectedNames() const;
    BluetoothModel *devices() const;
    bool detailed() const;
    void setDetailed(bool detailed);

    Q_INVOKABLE void setEnabled(bool enabled);

Q_SIGNALS:
    void stateChanged();
    void detailedChanged();

private:
    BackendThread<BluetoothWorker> m_backend;
    BluetoothModel *const m_devices;
    BluetoothState m_state;
    bool m_detailed = false;
};
