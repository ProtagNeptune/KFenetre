// SPDX-License-Identifier: GPL-2.0-or-later
// kfenetre-toastmirror: shows the notifications of Windows programs in Plasma. It does nothing unless the user turned
// it on ("kfenetre-ctl notifications on").
//   kfenetre-toastmirror            run until the session ends or the setting is turned off
//   kfenetre-toastmirror --status   only report through the exit code whether Windows gives access (toastconfig_win.h)

#include "toastmirror.h"

#include <QCoreApplication>
#include <QDBusConnection>

// After all Qt headers, see toastmirror.cpp
#include "toastconfig_win.h"
#include <windows.h>
#include <werapi.h>

#include <winrt/Windows.Foundation.h>

#include <cwchar>

int main(int argc, char **argv)
{
    // If this program crashes, the report for Microsoft must not contain its heap, where notification texts are
    WerSetFlags(WER_FAULT_REPORTING_FLAG_NOHEAP);

    if (std::wcsstr(GetCommandLineW(), L"--status")) {
        return int(ToastMirror::accessStatus());
    }
    if (!kfenetre::ToastConfig::read().enabled) {
        return 0;
    }

    // The main thread asks for access and starts programs: both want a single-threaded apartment with a message loop
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    QCoreApplication app(argc, argv);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qWarning("kfenetre-toastmirror: no session bus");
        return 1;
    }
    // one per session: a second one would show everything twice
    if (!bus.registerService(QStringLiteral("org.kfenetre.ToastMirror"))) {
        return 0;
    }

    ToastMirror mirror;
    return app.exec();
}
