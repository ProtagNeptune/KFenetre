/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "volumecontrol.h"

AudioModel::AudioModel(VolumeWorker::Kind kind, QObject *parent)
    : QAbstractListModel(parent)
    , m_kind(kind)
{
}

int AudioModel::count() const
{
    return int(m_entries.size());
}

int AudioModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant AudioModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) {
        return {};
    }
    const AudioEntry &entry = m_entries.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return entry.name;
    case DescriptionRole:
        return entry.description;
    case IconRole:
        // Kirigami.Icon takes an image as well as an icon name.
        return entry.icon.isNull() ? QVariant(QStringLiteral("application-x-executable")) : QVariant::fromValue(entry.icon);
    case PercentRole:
        return entry.percent;
    case MutedRole:
        return entry.muted;
    case IsDefaultRole:
        return entry.isDefault;
    case IsSystemSoundsRole:
        return entry.systemSounds;
    default:
        return {};
    }
}

QHash<int, QByteArray> AudioModel::roleNames() const
{
    return {
        {NameRole, QByteArrayLiteral("name")},
        {DescriptionRole, QByteArrayLiteral("description")},
        {IconRole, QByteArrayLiteral("iconSource")},
        {PercentRole, QByteArrayLiteral("percent")},
        {MutedRole, QByteArrayLiteral("muted")},
        {IsDefaultRole, QByteArrayLiteral("isDefault")},
        {IsSystemSoundsRole, QByteArrayLiteral("isSystemSounds")},
    };
}

void AudioModel::setEntries(const QList<AudioEntry> &entries)
{
    bool sameRows = entries.size() == m_entries.size();
    for (qsizetype i = 0; sameRows && i < entries.size(); ++i) {
        sameRows = entries.at(i).id == m_entries.at(i).id;
    }
    if (!sameRows) {
        const int oldCount = count();
        beginResetModel();
        m_entries = entries;
        endResetModel();
        if (oldCount != count()) {
            Q_EMIT countChanged();
        }
        Q_EMIT changed();
        return;
    }
    bool any = false;
    for (int i = 0; i < count(); ++i) {
        if (!(entries.at(i) == m_entries.at(i))) {
            m_entries[i] = entries.at(i);
            Q_EMIT dataChanged(index(i), index(i));
            any = true;
        }
    }
    if (any) {
        Q_EMIT changed();
    }
}

int AudioModel::defaultRow() const
{
    for (int i = 0; i < count(); ++i) {
        if (m_entries.at(i).isDefault) {
            return i;
        }
    }
    return -1;
}

AudioEntry AudioModel::entry(int row) const
{
    return m_entries.value(row);
}

void AudioModel::setPercent(int row, int percent)
{
    if (row < 0 || row >= count()) {
        return;
    }
    // Shown at once; the worker reports the real value a moment later.
    AudioEntry &entry = m_entries[row];
    entry.percent = qBound(0, percent, 100);
    entry.muted = entry.percent == 0;
    const QString id = entry.id;
    const int wanted = entry.percent;
    Q_EMIT dataChanged(index(row), index(row), {PercentRole, MutedRole});
    Q_EMIT changed();
    Q_EMIT percentRequested(int(m_kind), id, wanted);
}

void AudioModel::setMuted(int row, bool muted)
{
    if (row < 0 || row >= count()) {
        return;
    }
    m_entries[row].muted = muted;
    const QString id = m_entries.at(row).id;
    Q_EMIT dataChanged(index(row), index(row), {MutedRole});
    Q_EMIT changed();
    Q_EMIT mutedRequested(int(m_kind), id, muted);
}

void AudioModel::setDefault(int row)
{
    if (row >= 0 && row < count()) {
        Q_EMIT defaultRequested(m_entries.at(row).id);
    }
}

VolumeControl::VolumeControl(QObject *parent)
    : QObject(parent)
    , m_backend(QStringLiteral("kfenetre-volume"))
    , m_outputs(new AudioModel(VolumeWorker::Output, this))
    , m_inputs(new AudioModel(VolumeWorker::Input, this))
    , m_streams(new AudioModel(VolumeWorker::Stream, this))
{
    connectModel(m_outputs);
    connectModel(m_inputs);
    connectModel(m_streams);
    connect(m_outputs, &AudioModel::changed, this, &VolumeControl::outputChanged);
    connect(m_backend.worker(), &VolumeWorker::stateChanged, this, [this](const AudioState &state) {
        m_outputs->setEntries(state.outputs);
        m_inputs->setEntries(state.inputs);
        m_streams->setEntries(state.streams);
    });
    m_backend.start();
}

void VolumeControl::connectModel(AudioModel *model)
{
    connect(model, &AudioModel::percentRequested, this, [this](int kind, const QString &id, int percent) {
        m_backend.post([kind, id, percent](VolumeWorker *worker) {
            worker->setPercent(kind, id, percent);
        });
    });
    connect(model, &AudioModel::mutedRequested, this, [this](int kind, const QString &id, bool muted) {
        m_backend.post([kind, id, muted](VolumeWorker *worker) {
            worker->setMuted(kind, id, muted);
        });
    });
    connect(model, &AudioModel::defaultRequested, this, [this](const QString &id) {
        m_backend.post([id](VolumeWorker *worker) {
            worker->setDefault(id);
        });
    });
}

bool VolumeControl::available() const
{
    return m_outputs->defaultRow() >= 0;
}

int VolumeControl::percent() const
{
    return m_outputs->entry(m_outputs->defaultRow()).percent;
}

bool VolumeControl::muted() const
{
    return m_outputs->entry(m_outputs->defaultRow()).muted;
}

QString VolumeControl::deviceName() const
{
    return m_outputs->entry(m_outputs->defaultRow()).name;
}

AudioModel *VolumeControl::outputs() const
{
    return m_outputs;
}

AudioModel *VolumeControl::inputs() const
{
    return m_inputs;
}

AudioModel *VolumeControl::streams() const
{
    return m_streams;
}

bool VolumeControl::detailed() const
{
    return m_detailed;
}

void VolumeControl::setDetailed(bool detailed)
{
    if (m_detailed == detailed) {
        return;
    }
    m_detailed = detailed;
    m_backend.post([detailed](VolumeWorker *worker) {
        worker->setDetailed(detailed);
    });
    Q_EMIT detailedChanged();
}

void VolumeControl::changePercent(int delta)
{
    m_outputs->setPercent(m_outputs->defaultRow(), percent() + delta);
}

void VolumeControl::toggleMuted()
{
    m_outputs->setMuted(m_outputs->defaultRow(), !muted());
}

#include "moc_volumecontrol.cpp"
