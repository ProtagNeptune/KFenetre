// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
// kfenetre-sysstats: answers on the session D-Bus as org.kde.ksystemstats1, the service that Plasma's system monitor
// widgets (libksysguard) read their sensors from. On Linux that service is ksystemstats; here the numbers come from Windows.
// It measures only while a widget is subscribed. Without subscribers it has no timer running.

#include "sysstats.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QTimer>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qWarning("kfenetre-sysstats: no session bus");
        return 1;
    }

    // the same types, in the same order, as the ksystemstats daemon
    qDBusRegisterMetaType<KSysGuard::SensorData>();
    qDBusRegisterMetaType<KSysGuard::SensorInfo>();
    qDBusRegisterMetaType<KSysGuard::SensorDataList>();
    qDBusRegisterMetaType<KSysGuard::SensorInfoMap>();

    SysStats stats;
    new SysStatsAdaptor(&stats);
    if (!bus.registerObject(QStringLiteral("/org/kde/ksystemstats1"), &stats, QDBusConnection::ExportAdaptors)) {
        qWarning("kfenetre-sysstats: cannot export the object");
        return 1;
    }
    // one per session: the name is taken when another instance (or a real ksystemstats) runs
    if (!bus.registerService(QStringLiteral("org.kde.ksystemstats1"))) {
        return 0;
    }

    // leave with the session bus
    bus.connect(QString(),
                QStringLiteral("/org/freedesktop/DBus/Local"),
                QStringLiteral("org.freedesktop.DBus.Local"),
                QStringLiteral("Disconnected"),
                &app,
                SLOT(quit()));
    // ... and if that signal is ever missed: one very coarse check, twice a minute
    QTimer busCheck;
    busCheck.setTimerType(Qt::VeryCoarseTimer);
    busCheck.setInterval(30000);
    QObject::connect(&busCheck, &QTimer::timeout, &app, [] {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QCoreApplication::quit();
        }
    });
    busCheck.start();

    return app.exec();
}
