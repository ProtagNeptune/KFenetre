// SPDX-License-Identifier: GPL-2.0-or-later
//
// kfenetre-ctl: command line control of a running KFenetre session.
//   status | start [--mode hybrid|hidden] | stop | restore | dump [--out file]
//   notifications [status|on|off|exclude <program>|include <program>]
#include "ctloptions.h"
#include "recoveryfile_win.h"
#include "taskbar.h"
#include "toastconfig_win.h"
#include "windowguard_win.h"
#include "windowsbuild.h"

#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using kfenetre::CtlCommand;

std::wstring envVar(const wchar_t *name)
{
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD n = GetEnvironmentVariableW(name, buf, static_cast<DWORD>(std::size(buf)));
    return n > 0 && n < std::size(buf) ? std::wstring(buf, n) : std::wstring();
}

std::string narrow(const std::wstring &w)
{
    if (w.empty()) {
        return {};
    }
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring widen(const std::string &s)
{
    if (s.empty()) {
        return {};
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::wstring stateDir()
{
    return envVar(L"LOCALAPPDATA") + L"\\kfenetre";
}

bool fileExists(const std::wstring &p)
{
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring exeDir()
{
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring p = exe;
    return p.substr(0, p.find_last_of(L"\\/"));
}

struct Proc {
    DWORD pid;
    std::wstring name;
    std::wstring path;
};

std::vector<Proc> processes(const std::vector<std::wstring> &names)
{
    std::vector<Proc> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return out;
    }
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) {
        std::wstring n = e.szExeFile;
        std::wstring lower = n;
        std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
        if (std::find(names.begin(), names.end(), lower) == names.end()) {
            continue;
        }
        Proc p{e.th32ProcessID, n, {}};
        if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID)) {
            wchar_t buf[MAX_PATH * 2] = {};
            DWORD len = static_cast<DWORD>(std::size(buf));
            if (QueryFullProcessImageNameW(h, 0, buf, &len)) {
                p.path = std::wstring(buf, len);
            }
            CloseHandle(h);
        }
        out.push_back(std::move(p));
    }
    CloseHandle(snap);
    return out;
}

bool sessionRunning()
{
    const HANDLE session = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\KFenetreSession");
    if (!session) {
        return false;
    }
    CloseHandle(session);
    return true;
}

std::string tail(const std::wstring &path, int lines)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return "    (not found)\n";
    }
    std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    all.erase(std::remove(all.begin(), all.end(), '\0'), all.end());
    std::vector<std::string> v;
    std::istringstream in(all);
    for (std::string l; std::getline(in, l);) {
        if (!l.empty() && l.back() == '\r') {
            l.pop_back();
        }
        v.push_back(l.size() > 300 ? l.substr(0, 300) + "..." : l);
    }
    std::string out;
    for (std::size_t i = v.size() > static_cast<std::size_t>(lines) ? v.size() - lines : 0; i < v.size(); ++i) {
        out += "    " + v[i] + "\n";
    }
    return out.empty() ? "    (empty)\n" : out;
}

std::wstring newestLog(const std::wstring &dir, const std::wstring &prefix)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\" + prefix + L"*.log").c_str(), &fd);
    std::wstring best;
    FILETIME bestTime{};
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (best.empty() || CompareFileTime(&fd.ftLastWriteTime, &bestTime) > 0) {
                best = dir + L"\\" + fd.cFileName;
                bestTime = fd.ftLastWriteTime;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return best;
}

std::string status()
{
    std::ostringstream o;
    const kfenetre::WindowsVersion v = kfenetre::detectWindowsVersion();
    o << "Windows " << v.major << "." << v.minor << " build " << v.build << (kfenetre::isWindows11(v) ? " (Windows 11)" : "") << "\n";
    o << "Explorer taskbar window: " << (kfenetre::explorer::explorerRunning() ? "present" : "MISSING") << "\n";
    const std::wstring state = stateDir();
    o << "session:  " << (sessionRunning() ? "running" : "not running") << "\n";
    for (const wchar_t *n : {L"plasmashell.exe", L"kfenetre-tray.exe", L"kfenetre-globalaccel.exe", L"kfenetre-mprisbridge.exe", L"kfenetre-sysstats.exe", L"kfenetre-toastmirror.exe", L"explorer.exe"}) {
        const auto ps = processes({n});
        o << "  " << narrow(n) << ": ";
        if (ps.empty()) {
            o << "-\n";
        } else {
            for (std::size_t i = 0; i < ps.size(); ++i) {
                o << (i ? ", " : "") << ps[i].pid;
            }
            o << "\n";
        }
    }
    o << "recovery file: " << (kfenetre::RecoveryFile::exists(state) ? "PENDING" : "no") << "\n";
    o << "saved AppBar state: " << (fileExists(state + L"\\taskbar-state.txt") ? "yes (Hidden Mode active)" : "no") << "\n";
    return o.str();
}

int start(const CtlCommand &c)
{
    if (sessionRunning()) {
        std::fprintf(stderr, "a kfenetre-session is already running (see: kfenetre-ctl status)\n");
        return 1;
    }
    const std::wstring session = exeDir() + L"\\kfenetre-session.exe";
    if (!fileExists(session)) {
        std::fprintf(stderr, "kfenetre-session.exe not found next to kfenetre-ctl\n");
        return 1;
    }
    std::wstring cmd = L"\"" + session + L"\"" + (c.mode.empty() ? std::wstring() : L" --mode " + widen(c.mode));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &si, &pi)) {
        std::fprintf(stderr, "could not start kfenetre-session (error %lu)\n", GetLastError());
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    std::printf("started kfenetre-session (pid %lu)\n", pi.dwProcessId);
    return 0;
}

void touch(const std::wstring &path)
{
    CreateDirectoryW(stateDir().c_str(), nullptr);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
    }
}

int stop()
{
    if (!sessionRunning()) {
        std::printf("no kfenetre-session is running\n");
        return 0;
    }
    touch(stateDir() + L"\\stop-session.flag"); // a normal stop does not count as a failed start
    for (int i = 0; i < 150; ++i) {
        if (!sessionRunning()) {
            std::printf("session stopped, Explorer restored\n");
            return 0;
        }
        Sleep(100);
    }
    std::fprintf(stderr, "the session did not stop within 15 s; try: kfenetre-ctl restore\n");
    return 1;
}

int restore()
{
    kfenetre::HiddenWindow::showAllSoon(3000); // in case kfenetre-wm has crashed while a window wobbled
    // 1. ask a running session to wind down (it also kills Plasma and the tray host)
    if (sessionRunning()) {
        touch(kfenetre::RecoveryFile::path(stateDir()));
        for (int i = 0; i < 50 && sessionRunning(); ++i) {
            Sleep(100);
        }
    }
    // 2. whatever happened, put the taskbar back ourselves
    const std::wstring stateFile = stateDir() + L"\\taskbar-state.txt";
    const bool explorerWasRunning = kfenetre::explorer::explorerRunning();
    unsigned st = 0;
    bool haveState = false;
    if (std::ifstream f{stateFile}) {
        if (f >> st) {
            haveState = true;
            kfenetre::explorer::TaskbarHider::applyAppBarState(st);
        }
        f.close();
    }
    kfenetre::explorer::TaskbarHider h;
    h.forceRestore(); // shows the taskbars of all screens
    const bool ok = kfenetre::explorer::ensureExplorerRunning();
    if (ok && !explorerWasRunning) {
        // Explorer had to be started: only now is there a taskbar that can take the saved state back.
        if (haveState) {
            kfenetre::explorer::TaskbarHider::applyAppBarState(st);
        }
        kfenetre::explorer::TaskbarHider::showAll();
    }
    if (ok) {
        DeleteFileW(stateFile.c_str()); // otherwise keep it for the next attempt
    }
    kfenetre::RecoveryFile::remove(stateDir());
    kfenetre::HiddenWindow::showAllSoon(10'000); // if Explorer did not answer before
    std::printf("Explorer taskbar restored (%s)\n", ok ? "Explorer running" : "Explorer NOT running");
    return ok ? 0 : 1;
}

std::string dump()
{
    std::ostringstream o;
    o << "=== kfenetre-ctl dump ===\n" << status();
    for (const wchar_t *n : {L"KFENETRE_MODE", L"CRAFTROOT", L"DBUS_SESSION_BUS_ADDRESS", L"QT_STYLE_OVERRIDE", L"QT_PLUGIN_PATH"}) {
        const std::wstring v = envVar(n);
        o << narrow(n) << " = " << (v.empty() ? "(unset)" : narrow(v)) << "\n";
    }
    const std::wstring state = stateDir();
    o << "\n--- session.log (last 30) ---\n" << tail(state + L"\\session.log", 30);
    o << "\n--- replace-trial.log (last 15) ---\n" << tail(state + L"\\replace-trial.log", 15);
    const std::wstring ps = newestLog(state + L"\\logs", L"plasmashell-");
    o << "\n--- newest plasmashell log: " << (ps.empty() ? "(none)" : narrow(ps)) << " (last 40) ---\n";
    if (!ps.empty()) {
        o << tail(ps, 40);
    }
    return o.str();
}

/// Starts kfenetre-toastmirror, next to this program. With an exit code to fill in, waits for it.
bool runToastMirror(const wchar_t *arguments, DWORD *exitCode)
{
    const std::wstring exe = exeDir() + L"\\kfenetre-toastmirror.exe";
    std::wstring cmd = L"\"" + exe + L"\"" + arguments;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!fileExists(exe) || !CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
        std::fprintf(stderr, "kfenetre-toastmirror.exe is missing or could not be started\n");
        return false;
    }
    bool ok = true;
    if (exitCode) {
        ok = WaitForSingleObject(pi.hProcess, 15000) == WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess, exitCode);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok;
}

int notifications(const CtlCommand &c)
{
    kfenetre::ToastConfig config = kfenetre::ToastConfig::read();
    if (c.action == "status") {
        std::printf("Windows notifications in Plasma: %s\n", config.enabled ? "on" : "off");
        std::printf("kfenetre-toastmirror: %s\n", processes({L"kfenetre-toastmirror.exe"}).empty() ? "not running" : "running");
        for (const std::wstring &p : config.excluded) {
            std::printf("excluded: %s\n", narrow(p).c_str());
        }
        if (!config.enabled) {
            return 0; // do not even ask Windows
        }
        DWORD code = 0;
        if (!runToastMirror(L" --status", &code)) {
            return 1;
        }
        if (code >= kfenetre::ToastAccessAllowed) {
            std::printf("access: allowed, Windows returns %lu notification(s) now\n", code - kfenetre::ToastAccessAllowed);
        } else {
            std::printf("access: %s\n", code == kfenetre::ToastAccessDenied ? "denied in the Windows settings (Privacy & security > Notifications)"
                        : code == kfenetre::ToastAccessUndecided              ? "not decided yet"
                                                                              : "Windows did not answer");
        }
        return 0;
    }

    if (c.action == "on" || c.action == "off") {
        config.enabled = c.action == "on";
    } else {
        const std::wstring program = widen(c.program);
        const auto same = [&program](const std::wstring &p) {
            return CompareStringOrdinal(p.c_str(), -1, program.c_str(), -1, TRUE) == CSTR_EQUAL;
        };
        config.excluded.erase(std::remove_if(config.excluded.begin(), config.excluded.end(), same), config.excluded.end());
        if (c.action == "exclude") {
            config.excluded.push_back(program);
        }
    }
    if (!config.write()) {
        std::fprintf(stderr, "could not write the setting (error %lu)\n", GetLastError());
        return 1;
    }

    if (c.action == "on") {
        std::printf("On: KFenetre now reads the text of every notification of Windows programs, including messages, mail subjects and\n"
                    "login codes, to show it in Plasma; it neither saves nor logs it.\n"
                    "\nWindows still shows its own banners too. To see each notification once, turn on \"Do not disturb\" in the Windows\n"
                    "settings (System > Notifications). Windows then also stays silent while Plasma is not running.\n"
                    "Leave a program out with: kfenetre-ctl notifications exclude \"<name>\"\n");
        if (!processes({L"plasmashell.exe"}).empty() && processes({L"kfenetre-toastmirror.exe"}).empty()) {
            return runToastMirror(L"", nullptr) ? 0 : 1;
        }
    } else if (c.action == "off") {
        for (int i = 0; i < 150 && !processes({L"kfenetre-toastmirror.exe"}).empty(); ++i) { // it looks every few seconds
            Sleep(100);
        }
        const bool stopped = processes({L"kfenetre-toastmirror.exe"}).empty();
        std::printf("Off: %s\n", stopped ? "KFenetre does not read Windows notifications" : "kfenetre-toastmirror has not stopped yet");
        return stopped ? 0 : 1;
    } else {
        std::printf("%s: %s\n", c.action == "exclude" ? "left out from now on" : "no longer left out", c.program.c_str());
    }
    return 0;
}

void help()
{
    std::printf("kfenetre-ctl <command>\n"
                "  status                         show session, Explorer and Plasma state\n"
                "  start [--mode hybrid|hidden]  start kfenetre-session (detached)\n"
                "  stop                           stop the session and bring Explorer back\n"
                "  restore                        emergency: force Explorer's taskbar back, even without a session\n"
                "  dump [--out file]              diagnostic report for bug reports\n"
                "  notifications [on|off]         show the notifications of Windows programs in Plasma (default: off).\n"
                "                                 On means that KFenetre reads the text of all of them\n"
                "  notifications exclude <name>   leave a program out; include <name> undoes it\n"
                "\nRecovery hotkey (while a session runs): Ctrl+Alt+Shift+E\n");
}
} // namespace

int wmain(int argc, wchar_t **argv)
{
    if (argc > 1 && lstrcmpW(argv[1], kfenetre::WindowGuard::kArgument) == 0) { // started by kfenetre-wm
        return kfenetre::WindowGuard::run(argv + 2, argc - 2);
    }
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        args.push_back(narrow(argv[i]));
    }
    const CtlCommand c = CtlCommand::parse(args);
    if (!c.error.empty()) {
        std::fprintf(stderr, "kfenetre-ctl: %s\n\n", c.error.c_str());
        help();
        return 2;
    }
    switch (c.verb) {
    case CtlCommand::Verb::Status:
        std::fputs(status().c_str(), stdout);
        return 0;
    case CtlCommand::Verb::Start:
        return start(c);
    case CtlCommand::Verb::Stop:
        return stop();
    case CtlCommand::Verb::Restore:
        return restore();
    case CtlCommand::Verb::Dump: {
        const std::string report = dump();
        if (c.out.empty()) {
            std::fputs(report.c_str(), stdout);
        } else {
            std::ofstream f(widen(c.out), std::ios::binary);
            f << report;
            std::printf("report written to %s\n", c.out.c_str());
        }
        return 0;
    }
    case CtlCommand::Verb::Notifications:
        return notifications(c);
    default:
        help();
        return 0;
    }
}
