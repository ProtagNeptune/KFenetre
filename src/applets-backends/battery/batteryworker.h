/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QObject>

#include <memory>

class QTimer;

struct BatteryState {
    bool hasBattery = false;
    int percent = -1;
    bool pluggedIn = true;
    bool charging = false;
    bool batterySaver = false;
    int remainingMinutes = -1; // to empty, or to full while charging
    int health = -1; // full charge capacity in percent of the design capacity
    int powerMode = -1; // -1 unknown, 0 efficiency, 1 balanced, 2 performance
    bool powerModeAvailable = false;
    bool keepAwake = false;

    bool operator==(const BatteryState &) const = default;
};

/*
 * Reads the battery and the Windows power mode every 5 seconds, on its own thread: the battery driver and the power
 * service can take a while to answer.
 */
class BatteryWorker : public QObject
{
    Q_OBJECT

public:
    BatteryWorker();
    ~BatteryWorker() override;

    void start();
    void refresh();
    void setPowerMode(int mode);
    void setKeepAwake(bool keepAwake);

Q_SIGNALS:
    void stateChanged(const BatteryState &state);

private:
    void publish(BatteryState state, bool force = false);

    struct Private;
    std::unique_ptr<Private> d;
};
