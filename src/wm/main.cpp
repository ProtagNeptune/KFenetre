// SPDX-License-Identifier: GPL-2.0-or-later
// kfenetre-wm: window tiling and the window shortcuts of KWin, for the windows of Windows. Off by default, see WindowManager in
// session.ini. Started by kfenetre-session --run-launcher-shell. Windows still draws the windows and Explorer keeps running: this
// program only moves windows. With WobblyWindows it also hides the one that the user moves and shows a bent picture of it. If it
// ends meanwhile, kfenetre-ctl and kfenetre-session show the window again, see HiddenWindow.
#include "shortcuts.h"
#include "tileeditor.h"
#include "windowmanager.h"

#include "hiddenwindows_win.h"
#include "sessionconfig_win.h"
#include "sessionmutex_win.h"

#include <QAbstractNativeEventFilter>
#include <QApplication>
#include <QTimer>

#include <tlhelp32.h>

#include <cstdio>
#include <functional>
#include <memory>

#undef interface // objbase.h: clashes with QDBusConnection::interface()
#include <QDBusConnection>

namespace
{
using namespace kfenetre;

/// Ends this program when the user turns the option off. kfenetre-session starts it when it is turned on.
class OptionFilter : public QAbstractNativeEventFilter
{
public:
    explicit OptionFilter(std::function<void()> changed)
        : m_changed(std::move(changed))
    {
    }

    bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override
    {
        static const UINT changed = SessionConfig::windowManagerMessage();
        if (static_cast<MSG *>(message)->message == changed) {
            QTimer::singleShot(0, qApp, m_changed); // not in the middle of something else, and once for all windows is enough
        }
        return false;
    }

private:
    std::function<void()> m_changed;
};

/// Another program that tiles windows and uses the same keys and the same gestures. It goes first.
bool otherManagerRuns()
{
    const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (list == INVALID_HANDLE_VALUE) {
        return false;
    }
    bool found = false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(list, &entry); more && !found; more = Process32NextW(list, &entry)) {
        for (const wchar_t *name : {L"glazewm.exe", L"PowerToys.FancyZones.exe", L"komorebi.exe"}) {
            found = found || lstrcmpiW(entry.szExeFile, name) == 0;
        }
    }
    CloseHandle(list);
    return found;
}

/// See kfenetre-globalaccel: otherwise a static object of a KDE library can wait forever for a thread that Windows has ended
struct EndAfterMain {
    int code = 0;
    ~EndAfterMain()
    {
        std::fflush(nullptr);
        TerminateProcess(GetCurrentProcess(), UINT(code));
    }
};
} // namespace

int main(int argc, char **argv)
{
    if (!SessionConfig::windowManager() || !claimSessionInstance(kWindowManagerInstance)) {
        return 0;
    }
    EndAfterMain end;
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setQuitLockEnabled(false);
    app.setApplicationName(QStringLiteral("kfenetre-wm"));
    HiddenWindow::showAllSoon(); // left behind by a crash

    // kfenetre-globalaccel takes the shortcuts back if this name disappears
    QDBusConnection::sessionBus().registerService(QStringLiteral("org.kfenetre.WindowManager"));

    std::unique_ptr<wm::WindowManager> manager;
    std::unique_ptr<wm::TileEditor> editor;
    std::unique_ptr<wm::Shortcuts> shortcuts;
    const auto check = [&] {
        if (!SessionConfig::windowManager()) { // without a window, this program does not get the message
            app.quit();
        } else if (otherManagerRuns()) {
            if (manager) {
                qInfo("kfenetre-wm: another window manager runs, so this one waits");
            }
            shortcuts.reset();
            editor.reset();
            manager.reset();
        } else if (!manager) {
            manager = std::make_unique<wm::WindowManager>();
            editor = std::make_unique<wm::TileEditor>(*manager);
            shortcuts = std::make_unique<wm::Shortcuts>(*manager, *editor);
        }
        if (manager) {
            manager->setWobble(SessionConfig::wobblyWindows());
        }
    };
    OptionFilter filter(check);
    app.installNativeEventFilter(&filter);
    check();
    QTimer timer;
    timer.setInterval(10'000);
    QObject::connect(&timer, &QTimer::timeout, &timer, check);
    timer.start();

    end.code = app.exec();
    shortcuts.reset(); // gives the keys back to Windows
    editor.reset();
    manager.reset();
    app.removeNativeEventFilter(&filter);
    return end.code;
}
