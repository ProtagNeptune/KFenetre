/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "brightnesscontrol.h"

#include <QGuiApplication>
#include <QScreen>

BrightnessModel::BrightnessModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int BrightnessModel::count() const
{
    return int(m_displays.size());
}

int BrightnessModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant BrightnessModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) {
        return {};
    }
    const BrightnessEntry &display = m_displays.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return display.name;
    case PercentRole:
        return display.percent;
    case InternalRole:
        return display.internal;
    default:
        return {};
    }
}

QHash<int, QByteArray> BrightnessModel::roleNames() const
{
    return {
        {NameRole, QByteArrayLiteral("name")},
        {PercentRole, QByteArrayLiteral("percent")},
        {InternalRole, QByteArrayLiteral("isInternal")},
    };
}

void BrightnessModel::setDisplays(const QList<BrightnessEntry> &displays)
{
    bool sameRows = displays.size() == m_displays.size();
    for (qsizetype i = 0; sameRows && i < displays.size(); ++i) {
        sameRows = displays.at(i).id == m_displays.at(i).id && displays.at(i).name == m_displays.at(i).name;
    }
    if (sameRows) {
        for (int i = 0; i < count(); ++i) {
            if (!(displays.at(i) == m_displays.at(i))) {
                m_displays[i] = displays.at(i);
                Q_EMIT dataChanged(index(i), index(i));
            }
        }
    } else {
        const int oldCount = count();
        beginResetModel();
        m_displays = displays;
        endResetModel();
        if (oldCount != count()) {
            Q_EMIT countChanged();
        }
    }
    Q_EMIT changed();
}

const QList<BrightnessEntry> &BrightnessModel::displays() const
{
    return m_displays;
}

void BrightnessModel::setPercent(int row, int percent)
{
    if (row < 0 || row >= count()) {
        return;
    }
    const int wanted = qBound(0, percent, 100);
    m_displays[row].percent = wanted;
    const QString id = m_displays.at(row).id;
    Q_EMIT dataChanged(index(row), index(row), {PercentRole});
    Q_EMIT changed();
    Q_EMIT percentRequested(id, wanted);
}

BrightnessControl::BrightnessControl(QObject *parent)
    : QObject(parent)
    , m_backend(QStringLiteral("kfenetre-brightness"))
    , m_displays(new BrightnessModel(this))
{
    connect(m_displays, &BrightnessModel::changed, this, &BrightnessControl::changed);
    connect(m_displays, &BrightnessModel::percentRequested, this, [this](const QString &id, int percent) {
        m_backend.post([id, percent](BrightnessWorker *worker) {
            worker->setPercent(id, percent);
        });
    });
    connect(m_backend.worker(), &BrightnessWorker::displaysChanged, this, [this](const QList<BrightnessEntry> &displays) {
        m_displays->setDisplays(displays);
    });
    // Windows needs a moment before a new monitor answers.
    connect(qGuiApp, &QGuiApplication::screenAdded, this, [this] {
        scheduleRefresh(2000);
    });
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this] {
        scheduleRefresh(2000);
    });
    m_backend.start();
}

bool BrightnessControl::available() const
{
    return m_displays->count() > 0;
}

int BrightnessControl::percent() const
{
    return available() ? m_displays->displays().first().percent : 0;
}

BrightnessModel *BrightnessControl::displays() const
{
    return m_displays;
}

void BrightnessControl::scheduleRefresh(int milliseconds)
{
    m_backend.post([milliseconds](BrightnessWorker *worker) {
        worker->scheduleRefresh(milliseconds);
    });
}

void BrightnessControl::refresh()
{
    scheduleRefresh(0);
}

void BrightnessControl::changePercent(int delta)
{
    for (int row = 0; row < m_displays->count(); ++row) {
        m_displays->setPercent(row, m_displays->displays().at(row).percent + delta);
    }
}

#include "moc_brightnesscontrol.cpp"
