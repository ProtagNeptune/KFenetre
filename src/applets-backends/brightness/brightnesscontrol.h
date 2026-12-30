/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "backendthread.h"
#include "brightnessworker.h"

#include <QAbstractListModel>
#include <QObject>

#include <qqmlregistration.h>

// The screens whose brightness can be changed.
class BrightnessModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS

    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PercentRole,
        InternalRole,
    };

    explicit BrightnessModel(QObject *parent = nullptr);

    int count() const;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void setDisplays(const QList<BrightnessEntry> &displays);
    const QList<BrightnessEntry> &displays() const;

    Q_INVOKABLE void setPercent(int row, int percent);

Q_SIGNALS:
    void countChanged();
    void changed();
    void percentRequested(const QString &id, int percent);

private:
    QList<BrightnessEntry> m_displays;
};

// What the brightness widget shows. All WMI and DDC/CI calls happen in BrightnessWorker, on another thread.
class BrightnessControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool available READ available NOTIFY changed FINAL)
    // The brightness of the first screen; the built-in one if there is one
    Q_PROPERTY(int percent READ percent NOTIFY changed FINAL)
    Q_PROPERTY(BrightnessModel *displays READ displays CONSTANT FINAL)

public:
    explicit BrightnessControl(QObject *parent = nullptr);

    bool available() const;
    int percent() const;
    BrightnessModel *displays() const;

    Q_INVOKABLE void refresh();
    // Changes every screen.
    Q_INVOKABLE void changePercent(int delta);

Q_SIGNALS:
    void changed();

private:
    void scheduleRefresh(int milliseconds);

    BackendThread<BrightnessWorker> m_backend;
    BrightnessModel *const m_displays;
};
