/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QList>
#include <QObject>
#include <QString>

#include <memory>

// A paired device. Names are only kept in memory, for the list; nothing is stored or logged.
struct BluetoothEntry {
    QString id;
    QString name;
    QString type; // "headset", "keyboard" and so on; empty if unknown
    QString icon;
    bool connected = false;

    bool operator==(const BluetoothEntry &) const = default;
};

struct BluetoothState {
    bool available = false;
    bool enabled = false;
    bool switchable = false; // false if a physical switch turned Bluetooth off
    QList<BluetoothEntry> devices;

    bool operator==(const BluetoothState &) const = default;
};

// Follows the Bluetooth radio and the paired devices on its own thread; both can take seconds to answer.
class BluetoothWorker : public QObject
{
    Q_OBJECT

public:
    BluetoothWorker();
    ~BluetoothWorker() override;

    void start();
    void setDetailed(bool detailed);
    void setEnabled(bool enabled);

Q_SIGNALS:
    void stateChanged(const BluetoothState &state);

private:
    void refresh();

    struct Private;
    std::unique_ptr<Private> d;
};
