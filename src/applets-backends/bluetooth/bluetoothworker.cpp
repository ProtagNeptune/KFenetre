/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-License-Identifier: GPL-2.0-or-later

    The device types are adapted from windowsnetplugin/bluetoothcontroller.cpp of the MKKrisz plasma-windows project.
*/
#include "bluetoothworker.h"

#include "paireddevices.h"
#include "winrtradio.h"

#include <QTimer>

#include <algorithm>
#include <vector>

namespace
{
void setType(BluetoothEntry &entry, const char *type, const char *icon)
{
    entry.type = QString::fromLatin1(type);
    entry.icon = QString::fromLatin1(icon);
}

// Types and icons as in BluezQt, from the class of device (classic) or the GATT appearance (low energy).
void classify(BluetoothEntry &entry, const PairedDevice &device)
{
    const int minor = qMax(0, device.minorClass);
    switch (device.majorClass) {
    case 1:
        return setType(entry, "computer", "computer");
    case 2:
        return setType(entry, "phone", "smartphone");
    case 3:
        return setType(entry, "network", "network-wireless");
    case 4:
        if (minor == 1 || minor == 2) {
            return setType(entry, "headset", "audio-headset");
        }
        if (minor == 6) {
            return setType(entry, "headphones", "audio-headphones");
        }
        return setType(entry, "audio", "audio-card");
    case 5:
        if ((minor & 0x0f) == 1 || (minor & 0x0f) == 2) {
            return setType(entry, "joypad", "input-gaming");
        }
        if ((minor & 0x0f) == 5) {
            return setType(entry, "tablet", "input-tablet");
        }
        if (minor & 0x20) {
            return setType(entry, "mouse", "input-mouse");
        }
        return setType(entry, "keyboard", "input-keyboard");
    case 6:
        return (minor & 0x20) ? setType(entry, "printer", "printer") : setType(entry, "camera", "camera-photo");
    default:
        break;
    }

    if (device.appearance > 0) {
        const int category = device.appearance >> 6;
        const int detail = device.appearance & 0x3f;
        if (category == 1) {
            return setType(entry, "phone", "smartphone");
        }
        if (category == 2) {
            return setType(entry, "computer", "computer");
        }
        if (category == 33 || category == 37) {
            return setType(entry, "headphones", "audio-headphones");
        }
        if (category == 15) { // human interface device
            switch (detail) {
            case 1:
                return setType(entry, "keyboard", "input-keyboard");
            case 2:
                return setType(entry, "mouse", "input-mouse");
            case 3:
            case 4:
                return setType(entry, "joypad", "input-gaming");
            case 5:
                return setType(entry, "tablet", "input-tablet");
            default:
                break;
            }
        }
    }
    setType(entry, "", "preferences-system-bluetooth");
}
}

struct BluetoothWorker::Private {
    bool detailed = false;
    bool sent = false;
    int passes = 0;
    QTimer *poll = nullptr;
    BluetoothState state;
};

BluetoothWorker::BluetoothWorker()
    : d(std::make_unique<Private>())
{
}

BluetoothWorker::~BluetoothWorker()
{
    forgetPairedDevices();
}

void BluetoothWorker::start()
{
    WinRtRadio::initThread();
    d->poll = new QTimer(this);
    connect(d->poll, &QTimer::timeout, this, &BluetoothWorker::refresh);
    d->poll->start(10000);
    refresh();
}

void BluetoothWorker::setDetailed(bool detailed)
{
    d->detailed = detailed;
    d->poll->start(detailed ? 3000 : 10000);
    if (detailed) {
        refresh();
    }
}

void BluetoothWorker::refresh()
{
    const WinRtRadio::State radio = WinRtRadio::radioState(WinRtRadio::Kind::Bluetooth);
    BluetoothState fresh;
    fresh.available = radio != WinRtRadio::State::Missing;
    fresh.enabled = radio == WinRtRadio::State::On;
    fresh.switchable = fresh.enabled || radio == WinRtRadio::State::Off;

    if (!fresh.enabled) {
        forgetPairedDevices();
        d->passes = 0;
    } else if (d->detailed || d->passes++ % 3 == 0) {
        const std::vector<PairedDevice> devices = readPairedDevices();
        for (const PairedDevice &device : devices) {
            BluetoothEntry entry;
            entry.id = QString::fromStdWString(device.id);
            entry.name = QString::fromStdWString(device.name);
            entry.connected = device.connected;
            classify(entry, device);
            fresh.devices.append(entry);
        }
        std::sort(fresh.devices.begin(), fresh.devices.end(), [](const BluetoothEntry &a, const BluetoothEntry &b) {
            if (a.connected != b.connected) {
                return a.connected;
            }
            const int order = a.name.compare(b.name, Qt::CaseInsensitive);
            return order != 0 ? order < 0 : a.id < b.id;
        });
    } else {
        fresh.devices = d->state.devices; // in the background, the devices are read every 30 seconds
    }

    if (d->sent && fresh == d->state) {
        return;
    }
    d->state = fresh;
    d->sent = true;
    Q_EMIT stateChanged(fresh);
}

void BluetoothWorker::setEnabled(bool enabled)
{
    WinRtRadio::setRadioState(WinRtRadio::Kind::Bluetooth, enabled);
    d->passes = 0;
    d->sent = false; // always answer, so that the switch shows the real state even if Windows refused
    refresh();
}

#include "moc_bluetoothworker.cpp"
