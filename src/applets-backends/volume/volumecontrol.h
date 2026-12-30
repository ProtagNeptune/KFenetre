/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "backendthread.h"
#include "volumeworker.h"

#include <QAbstractListModel>
#include <QObject>
#include <QString>

#include <qqmlregistration.h>

// Output devices, input devices or applications, with their volume.
class AudioModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS

    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        DescriptionRole,
        IconRole,
        PercentRole,
        MutedRole,
        IsDefaultRole,
        IsSystemSoundsRole,
    };

    explicit AudioModel(VolumeWorker::Kind kind, QObject *parent = nullptr);

    int count() const;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setEntries(const QList<AudioEntry> &entries);
    int defaultRow() const;
    AudioEntry entry(int row) const;

    Q_INVOKABLE void setPercent(int row, int percent);
    Q_INVOKABLE void setMuted(int row, bool muted);
    Q_INVOKABLE void setDefault(int row);

Q_SIGNALS:
    void countChanged();
    void changed();
    void percentRequested(int kind, const QString &id, int percent);
    void mutedRequested(int kind, const QString &id, bool muted);
    void defaultRequested(const QString &id);

private:
    const VolumeWorker::Kind m_kind;
    QList<AudioEntry> m_entries;
};

// What the volume widget shows. All Core Audio calls happen in VolumeWorker, on another thread.
class VolumeControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    // The default output device
    Q_PROPERTY(bool available READ available NOTIFY outputChanged FINAL)
    Q_PROPERTY(int percent READ percent NOTIFY outputChanged FINAL)
    Q_PROPERTY(bool muted READ muted NOTIFY outputChanged FINAL)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY outputChanged FINAL)

    Q_PROPERTY(AudioModel *outputs READ outputs CONSTANT FINAL)
    Q_PROPERTY(AudioModel *inputs READ inputs CONSTANT FINAL)
    Q_PROPERTY(AudioModel *streams READ streams CONSTANT FINAL)
    // True while the popup is open: also follows the applications.
    Q_PROPERTY(bool detailed READ detailed WRITE setDetailed NOTIFY detailedChanged FINAL)

public:
    explicit VolumeControl(QObject *parent = nullptr);

    bool available() const;
    int percent() const;
    bool muted() const;
    QString deviceName() const;
    AudioModel *outputs() const;
    AudioModel *inputs() const;
    AudioModel *streams() const;
    bool detailed() const;
    void setDetailed(bool detailed);

    Q_INVOKABLE void changePercent(int delta);
    Q_INVOKABLE void toggleMuted();

Q_SIGNALS:
    void outputChanged();
    void detailedChanged();

private:
    void connectModel(AudioModel *model);

    BackendThread<VolumeWorker> m_backend;
    AudioModel *const m_outputs;
    AudioModel *const m_inputs;
    AudioModel *const m_streams;
    bool m_detailed = false;
};
