/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QList>
#include <QObject>
#include <QString>

#include <memory>

// A screen whose brightness Windows can change.
struct BrightnessEntry {
    QString id;
    QString name; // empty for the built-in screen
    int percent = 0;
    bool internal = false;

    bool operator==(const BrightnessEntry &) const = default;
};

/*
 * Reads and sets the brightness on its own thread: the built-in screen through WMI, external ones through DDC/CI. A
 * monitor can take a second to answer, so the screens are only read at the start, after a screen change and when the
 * popup opens.
 */
class BrightnessWorker : public QObject
{
    Q_OBJECT

public:
    BrightnessWorker();
    ~BrightnessWorker() override;

    void start();
    void scheduleRefresh(int milliseconds);
    void setPercent(const QString &id, int percent);

Q_SIGNALS:
    void displaysChanged(const QList<BrightnessEntry> &displays);

private:
    void refresh();
    void flush();

    struct Private;
    std::unique_ptr<Private> d;
};
