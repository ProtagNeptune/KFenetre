// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
// kfenetre-sysstats: the org.kde.ksystemstats1 service of Plasma's system monitor widgets, with data from Windows.
#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariant>

#include <systemstats/SensorInfo.h>

class SysStats : public QObject
{
    Q_OBJECT
public:
    explicit SysStats(QObject *parent = nullptr);

    QHash<QString, KSysGuard::SensorInfo> allSensors();
    QHash<QString, KSysGuard::SensorInfo> sensors(const QStringList &ids);
    KSysGuard::SensorDataList sensorData(const QStringList &ids);
    void subscribe(const QString &client, const QStringList &ids);
    void unsubscribe(const QString &client, const QStringList &ids);

Q_SIGNALS:
    void sensorAdded(const QString &sensorId);
    void sensorRemoved(const QString &sensorId);

private:
    enum Subsystem { Cpu = 0, Memory, Disk, Network, Os, SubsystemCount };
    struct Sensor {
        KSysGuard::SensorInfo info;
        QVariant value;
    };
    struct CpuTimes {
        quint64 idle = 0;
        quint64 kernel = 0; // includes idle
        quint64 user = 0;
    };
    struct Core {
        QString usage, system, user, frequency;
        CpuTimes prev;
    };
    struct Drive {
        QString prefix; // "disk/C/"
        quint64 total = 0;
        quint64 free = 0;
        quint64 read = 0;
        quint64 written = 0;
        bool hasCounters = false; // the volume answers IOCTL_DISK_PERFORMANCE
        bool primed = false;
    };
    struct Adapter {
        QString prefix; // "network/Wi-Fi/"
        quint64 in = 0;
        quint64 out = 0;
        bool primed = false;
        bool seen = false;
    };

    void add(const QString &id, const QString &name, const QString &shortName, QMetaType::Type type, KSysGuard::Unit unit, qreal max = 0);
    void set(const QString &id, const QVariant &value);
    void removeObject(const QString &prefix, bool announce);

    void setupCpu();
    void setupMemory();
    void setupDiskTotals();
    void setupNetworkTotals();
    void sampleCpu();
    void sampleMemory();
    void sampleDriveList(bool announce);
    void sampleDisks();
    void sampleNetwork(bool announce);
    void sampleOs();

    void updateActive();
    void frame();
    void refreshIfIdle();
    void clientGone(const QString &service);
    double elapsed(Subsystem s);

    QHash<QString, Sensor> m_sensors;
    QHash<QString, QString> m_groups; // "cpu" and "cpu/all" -> name shown in the sensor tree
    QHash<QString, QHash<QString, int>> m_clients; // D-Bus name -> sensor id -> number of subscriptions
    QDBusServiceWatcher m_watcher;
    QTimer m_timer;
    QElapsedTimer m_clock;
    qint64 m_previous[SubsystemCount] = {};
    bool m_active[SubsystemCount] = {};
    qint64 m_lastIdleRefresh = 0;
    int m_frames = 0;

    void *m_ntQuery = nullptr; // NtQuerySystemInformation
    QList<Core> m_cores;
    CpuTimes m_allPrev;
    quint64 m_pageSize = 4096;
    bool m_hasSwap = false;
    QMap<char, Drive> m_drives;
    QHash<quint64, Adapter> m_adapters; // by interface LUID
};

// The D-Bus face of SysStats. Method and signal names and types are those of org.kde.ksystemstats1.xml in libksysguard.
class SysStatsAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.ksystemstats1")
public:
    explicit SysStatsAdaptor(SysStats *parent);

public Q_SLOTS:
    QHash<QString, KSysGuard::SensorInfo> allSensors();
    QHash<QString, KSysGuard::SensorInfo> sensors(const QStringList &sensorsIds);
    void subscribe(const QStringList &sensorIds, const QDBusMessage &message);
    void unsubscribe(const QStringList &sensorIds, const QDBusMessage &message);
    KSysGuard::SensorDataList sensorData(const QStringList &sensorIds);

Q_SIGNALS:
    void sensorAdded(const QString &sensorId);
    void sensorRemoved(const QString &sensorId);
    void newSensorData(const KSysGuard::SensorDataList &sensorData);
    void sensorMetaDataChanged(const QHash<QString, KSysGuard::SensorInfo> &metaData);

private:
    SysStats *const m_stats;
};
