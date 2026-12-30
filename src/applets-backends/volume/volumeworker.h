/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QString>

#include <memory>

// One device or one application.
struct AudioEntry {
    QString id;
    QString name;
    QString description;
    QImage icon; // applications only
    int percent = 0;
    bool muted = false;
    bool isDefault = false;
    bool systemSounds = false;

    bool operator==(const AudioEntry &other) const
    {
        return id == other.id && name == other.name && description == other.description && icon.cacheKey() == other.icon.cacheKey()
            && percent == other.percent && muted == other.muted && isDefault == other.isDefault && systemSounds == other.systemSounds;
    }
};

struct AudioState {
    QList<AudioEntry> outputs;
    QList<AudioEntry> inputs;
    QList<AudioEntry> streams; // only up to date while the popup is open

    bool operator==(const AudioState &other) const
    {
        return outputs == other.outputs && inputs == other.inputs && streams == other.streams;
    }
};

/*
 * Talks to Core Audio on its own thread. Windows reports volume and device changes; the timer is a safety net, and it
 * follows the applications while the popup is open.
 */
class VolumeWorker : public QObject
{
    Q_OBJECT

public:
    enum Kind {
        Output,
        Input,
        Stream,
    };

    VolumeWorker();
    ~VolumeWorker() override;

    void start();
    void setDetailed(bool detailed);
    void setPercent(int kind, const QString &id, int percent);
    void setMuted(int kind, const QString &id, bool muted);
    void setDefault(const QString &id);
    void scheduleRefresh();

Q_SIGNALS:
    void stateChanged(const AudioState &state);

private:
    void refresh();

    struct Private;
    std::unique_ptr<Private> d;
};
