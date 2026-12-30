// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
// kfenetre-mprisbridge: publishes the media sessions Windows knows (browsers, Spotify, Media Player ...) as MPRIS2
// players on the session D-Bus, so that Plasma's media controller and task manager can show and control them.
// The bridge itself (mprisbridge.h/.cpp) comes from Plasma-in-Win11, where it runs inside the tray host.

#include "mprisbridge.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDir>
#include <QStandardPaths>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qWarning("kfenetre-mprisbridge: no session bus");
        return 1;
    }
    // one bridge per session: a second one would publish every player twice
    if (!bus.registerService(QStringLiteral("org.kfenetre.MprisBridge"))) {
        return 0;
    }

    // cover images of an earlier run
    QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/kfenetre-mpris")).removeRecursively();

    MprisBridge bridge;
    return app.exec();
}
