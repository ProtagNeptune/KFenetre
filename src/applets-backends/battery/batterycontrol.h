/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "backendthread.h"
#include "batteryworker.h"

#include <QObject>

#include <qqmlregistration.h>

class BatteryControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool hasBattery READ hasBattery NOTIFY stateChanged FINAL)
    Q_PROPERTY(int percent READ percent NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool pluggedIn READ pluggedIn NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool charging READ charging NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool batterySaver READ batterySaver NOTIFY stateChanged FINAL)
    Q_PROPERTY(int remainingMinutes READ remainingMinutes NOTIFY stateChanged FINAL)
    Q_PROPERTY(int health READ health NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool powerModeAvailable READ powerModeAvailable NOTIFY stateChanged FINAL)
    // 0 efficiency, 1 balanced, 2 performance, -1 unknown
    Q_PROPERTY(int powerMode READ powerMode NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool keepAwake READ keepAwake NOTIFY stateChanged FINAL)

public:
    explicit BatteryControl(QObject *parent = nullptr);

    bool hasBattery() const;
    int percent() const;
    bool pluggedIn() const;
    bool charging() const;
    bool batterySaver() const;
    int remainingMinutes() const;
    int health() const;
    bool powerModeAvailable() const;
    int powerMode() const;
    bool keepAwake() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setPowerMode(int mode);
    Q_INVOKABLE void setKeepAwake(bool keepAwake);

Q_SIGNALS:
    void stateChanged();

private:
    BackendThread<BatteryWorker> m_backend;
    BatteryState m_state;
};
