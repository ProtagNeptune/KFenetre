/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "batterycontrol.h"

BatteryControl::BatteryControl(QObject *parent)
    : QObject(parent)
    , m_backend(QStringLiteral("kfenetre-battery"))
{
    connect(m_backend.worker(), &BatteryWorker::stateChanged, this, [this](const BatteryState &state) {
        m_state = state;
        Q_EMIT stateChanged();
    });
    m_backend.start();
}

bool BatteryControl::hasBattery() const
{
    return m_state.hasBattery;
}

int BatteryControl::percent() const
{
    return m_state.percent;
}

bool BatteryControl::pluggedIn() const
{
    return m_state.pluggedIn;
}

bool BatteryControl::charging() const
{
    return m_state.charging;
}

bool BatteryControl::batterySaver() const
{
    return m_state.batterySaver;
}

int BatteryControl::remainingMinutes() const
{
    return m_state.remainingMinutes;
}

int BatteryControl::health() const
{
    return m_state.health;
}

bool BatteryControl::powerModeAvailable() const
{
    return m_state.powerModeAvailable;
}

int BatteryControl::powerMode() const
{
    return m_state.powerMode;
}

bool BatteryControl::keepAwake() const
{
    return m_state.keepAwake;
}

void BatteryControl::refresh()
{
    m_backend.post([](BatteryWorker *worker) {
        worker->refresh();
    });
}

void BatteryControl::setPowerMode(int mode)
{
    // Shown at once; the worker reports the real value a moment later.
    m_state.powerMode = mode;
    Q_EMIT stateChanged();
    m_backend.post([mode](BatteryWorker *worker) {
        worker->setPowerMode(mode);
    });
}

void BatteryControl::setKeepAwake(bool keepAwake)
{
    m_state.keepAwake = keepAwake;
    Q_EMIT stateChanged();
    m_backend.post([keepAwake](BatteryWorker *worker) {
        worker->setKeepAwake(keepAwake);
    });
}

#include "moc_batterycontrol.cpp"
