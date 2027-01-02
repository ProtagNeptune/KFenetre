// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "shellprocesses.h"

using namespace kfenetre;

int main()
{
    const std::string bin = "C:\\Users\\Test\\AppData\\Local\\Programs\\KFenetre\\runtime\\bin";
    const auto kind = [&bin](const std::string &name) {
        return classifySessionProcess(bin + "\\" + name, bin);
    };

    CHECK(kind("kfenetre-session.exe") == SessionProcess::ShellLauncher);

    // Plasma itself stops with the session.
    CHECK(kind("plasmashell.exe") == SessionProcess::Shell);
    CHECK(kind("kfenetre-tray.exe") == SessionProcess::Shell);
    CHECK(kind("kfenetre-globalaccel.exe") == SessionProcess::Shell);
    CHECK(kind("kfenetre-wm.exe") == SessionProcess::Shell);
    CHECK(kind("kfenetre-mprisbridge.exe") == SessionProcess::Shell);
    CHECK(kind("kfenetre-sysstats.exe") == SessionProcess::Shell);
    CHECK(kind("kfenetre-toastmirror.exe") == SessionProcess::Shell);
    CHECK(kind("ksmserver-logout-greeter.exe") == SessionProcess::Shell);

    // Shared services only stop when no KDE app needs them.
    CHECK(kind("dbus-daemon.exe") == SessionProcess::Support);
    CHECK(kind("kioworker.exe") == SessionProcess::Support);

    // Apps opened from Plasma stay open.
    CHECK(kind("dolphin.exe") == SessionProcess::KdeApp);
    CHECK(kind("systemsettings.exe") == SessionProcess::KdeApp);
    CHECK(classifySessionProcess("C:\\Windows\\System32\\notepad.exe", bin) == SessionProcess::OtherApp);
    CHECK(classifySessionProcess("C:\\Windows\\System32\\cmd.exe", bin) == SessionProcess::OtherApp);

    // Plasma must stop even if Windows reports its directory in another form.
    CHECK(classifySessionProcess("D:\\Junction\\bin\\plasmashell.exe", bin) == SessionProcess::Shell);
    CHECK(classifySessionProcess("plasmashell.exe", "") == SessionProcess::Shell);

    // Services and apps with the same name elsewhere are not ours.
    CHECK(classifySessionProcess("C:\\msys64\\usr\\bin\\dbus-daemon.exe", bin) == SessionProcess::OtherApp);
    CHECK(classifySessionProcess(bin + "2\\dbus-daemon.exe", bin) == SessionProcess::OtherApp);
    CHECK(classifySessionProcess(bin + "\\myplasmashell.exe", bin) == SessionProcess::KdeApp);

    // Case and slashes do not matter; missing data never means "stop it".
    CHECK(classifySessionProcess("c:/users/test/appdata/local/programs/kfenetre/runtime/bin/PlasmaShell.EXE", bin + "\\") == SessionProcess::Shell);
    CHECK(classifySessionProcess("", bin) == SessionProcess::OtherApp);
    CHECK(classifySessionProcess("dolphin.exe", "") == SessionProcess::OtherApp);
    CHECK(classifySessionProcess(bin, bin) == SessionProcess::OtherApp);

    // A cancelled shutdown may have ended a part of Plasma.
    CHECK(isLastingProcess(bin + "\\PlasmaShell.exe"));
    CHECK(isLastingProcess(bin + "\\dbus-daemon.exe"));
    CHECK(!isLastingProcess(bin + "\\krunner.exe"));
    CHECK(!isLastingProcess(bin + "\\dolphin.exe"));
    CHECK(!isLastingProcess(""));
    CHECK(isMessageBus(bin + "\\DBus-Daemon.exe"));
    CHECK(!isMessageBus(bin + "\\dbus-launch.exe"));
    CHECK(worksWithoutMessageBus(bin + "\\kioworker.exe"));
    CHECK(!worksWithoutMessageBus(bin + "\\kactivitymanagerd.exe"));
    CHECK(!lostProcess({}, {}));
    CHECK(!lostProcess({}, {"a.exe"}));
    CHECK(!lostProcess({"b.exe", "A.exe"}, {"a.exe", "c.exe", "B.exe"}));
    CHECK(lostProcess({"a.exe", "b.exe"}, {"a.exe"}));
    CHECK(lostProcess({"tray.exe", "tray.exe"}, {"tray.exe"}));
    return kfResult();
}
