// SPDX-License-Identifier: GPL-2.0-or-later
#include "shellprocesses.h"

#include <algorithm>
#include <initializer_list>

namespace kfenetre
{

namespace
{
std::string normalized(std::string s)
{
    for (char &c : s) {
        if (c == '/') {
            c = '\\';
        } else if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return s;
}

std::string fileName(const std::string &path)
{
    const std::string p = normalized(path);
    return p.substr(p.find_last_of('\\') + 1); // npos + 1 == 0: the whole string
}

bool isOneOf(const std::string &name, std::initializer_list<const char *> names)
{
    return std::any_of(names.begin(), names.end(), [&name](const char *n) {
        return name == n;
    });
}
} // namespace

bool isMessageBus(const std::string &path)
{
    return fileName(path) == "dbus-daemon.exe";
}

bool worksWithoutMessageBus(const std::string &path)
{
    return fileName(path) == "kioworker.exe";
}

bool isLastingProcess(const std::string &path)
{
    return isOneOf(fileName(path),
                   {"plasmashell.exe", "kfenetre-tray.exe", "kfenetre-globalaccel.exe", "kfenetre-mprisbridge.exe", "dbus-daemon.exe", "kactivitymanagerd.exe"});
}

bool lostProcess(std::vector<std::string> before, std::vector<std::string> now)
{
    for (std::vector<std::string> *list : {&before, &now}) {
        for (std::string &path : *list) {
            path = normalized(path);
        }
        std::sort(list->begin(), list->end());
    }
    return !std::includes(now.begin(), now.end(), before.begin(), before.end());
}

SessionProcess classifySessionProcess(const std::string &path, const std::string &runtimeBin)
{
    const std::string p = normalized(path);
    std::string dir = normalized(runtimeBin);
    const std::string name = p.substr(p.find_last_of('\\') + 1); // npos + 1 == 0: the whole string
    if (name == "kfenetre-session.exe") {
        return SessionProcess::ShellLauncher;
    }
    if (isOneOf(name, {"plasmashell.exe", "krunner.exe", "kfenetre-tray.exe", "kfenetre-globalaccel.exe", "kfenetre-wm.exe", "kfenetre-mprisbridge.exe", "kfenetre-sysstats.exe", "kfenetre-toastmirror.exe", "kfenetre-appsync.exe",
                       "ksmserver-logout-greeter.exe"})) {
        return SessionProcess::Shell;
    }
    while (!dir.empty() && dir.back() == '\\') {
        dir.pop_back();
    }
    if (dir.empty() || p.size() <= dir.size() + 1 || p.compare(0, dir.size(), dir) != 0 || p[dir.size()] != '\\') {
        return SessionProcess::OtherApp;
    }
    if (isOneOf(name, {"dbus-daemon.exe", "dbus-launch.exe", "kactivitymanagerd.exe", "kded6.exe", "kiod6.exe", "kioworker.exe", "kbuildsycoca6.exe"})) {
        return SessionProcess::Support;
    }
    return SessionProcess::KdeApp;
}

} // namespace kfenetre
