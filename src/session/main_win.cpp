// SPDX-License-Identifier: GPL-2.0-or-later
//
// kfenetre-session: starts the Plasma shell, restarts it when it crashes, and gets Explorer back when
// things go wrong. Plain Win32 (no Qt) so it keeps working when everything else is broken.
//
//   - launcher:   cmd /c launch-plasmashell.cmd, inside a job object, which lists everything Plasma started.
//                 Ending the session stops Plasma's own processes; apps opened from Plasma stay open
//   - watchdog:   exit code != 0 counts as a crash (WatchdogPolicy); too many crashes => Explorer fallback
//   - Hidden Mode:  Explorer's taskbar is hidden/auto-hidden from the moment Plasma has a panel, restored afterwards
//   - sign-in:    with --autostart, Plasma does not start if the last three starts failed (StartGuard)
//   - recovery:   Ctrl+Alt+Shift+E (RegisterHotKey, works even if Plasma is frozen) or the file
//                 %LOCALAPPDATA%\kfenetre\restore-explorer.txt => stop Plasma, restore Explorer, exit
//   - end of the Windows session: Explorer's taskbar is put back before Windows ends us, because Explorer saves its
//                 auto-hide setting for the next session. Nothing is touched while the shutdown can still be cancelled
#include "launchershell_win.h"
#include "launchpolicy.h"
#include "lostwindows.h"
#include "panelwait.h"
#include "recoveryfile_win.h"
#include "sessionconfig_win.h"
#include "sessionmessages.h"
#include "sessionoptions.h"
#include "shellprocesses.h"
#include "startguard.h"
#include "taskbar.h"
#include "watchdogpolicy.h"

#include <windows.h>
#include <share.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace
{
using kfenetre::SessionOptions;
using kfenetre::SessionProcess;
using kfenetre::SessionToken;
using kfenetre::StartGuard;
using kfenetre::WatchdogPolicy;

constexpr int kHotkeyId = 1;
FILE *g_log = nullptr;

/// What Windows told us about the end of the session (sign out, restart, shut down).
struct EndSession {
    kfenetre::explorer::TaskbarHider *hider = nullptr;
    std::wstring stateFile;
    bool asked = false; ///< WM_QUERYENDSESSION came: it may still be cancelled.
    bool ended = false; ///< WM_ENDSESSION: Windows ends this process as soon as the message is handled.
    bool cancelled = false; ///< Another program or the user stopped the shutdown.
    std::wstring failuresFile; ///< Empty once the start of Plasma counts as good.
    unsigned failuresAfterNormalEnd = 0;
};
EndSession g_endSession;

bool writeNumber(const std::wstring &path, unsigned number);

/// The session ends early without a problem: this start does not count as failed.
void forgetThisStart()
{
    if (!g_endSession.failuresFile.empty()) {
        writeNumber(g_endSession.failuresFile, g_endSession.failuresAfterNormalEnd);
        g_endSession.failuresFile.clear();
    }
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

std::wstring envVar(const wchar_t *name)
{
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD n = GetEnvironmentVariableW(name, buf, static_cast<DWORD>(std::size(buf)));
    return n > 0 && n < std::size(buf) ? std::wstring(buf, n) : std::wstring();
}

bool fileExists(const std::wstring &p)
{
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring dirOf(const std::wstring &p)
{
    const auto i = p.find_last_of(L"\\/");
    return i == std::wstring::npos ? std::wstring() : p.substr(0, i);
}

void logf(const char *fmt, ...)
{
    if (!g_log) {
        return;
    }
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::fprintf(g_log, "%04d-%02d-%02dT%02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(g_log, fmt, ap);
    va_end(ap);
    std::fputc('\n', g_log);
    std::fflush(g_log);
}

/// Gives the taskbar setting back while Windows ends the session. Explorer can take seconds to answer then, and Windows waits
/// for this program meanwhile, so another thread asks. That thread ends with this program.
bool giveStateToExplorer(unsigned state)
{
    const HANDLE thread = CreateThread(nullptr, 0, [](void *data) -> DWORD {
        return kfenetre::explorer::TaskbarHider::applyAppBarState(static_cast<unsigned>(reinterpret_cast<UINT_PTR>(data))) ? 1 : 0;
    }, reinterpret_cast<void *>(static_cast<UINT_PTR>(state)), 0, nullptr);
    if (!thread) {
        return false;
    }
    const ULONGLONG end = GetTickCount64() + 1000;
    bool done = false;
    for (ULONGLONG now = GetTickCount64(); !done && now < end; now = GetTickCount64()) {
        // Explorer can send a message to our window about the change, and wait for the answer.
        done = MsgWaitForMultipleObjects(1, &thread, FALSE, static_cast<DWORD>(end - now), QS_SENDMESSAGE) == WAIT_OBJECT_0;
        MSG msg;
        PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
    DWORD given = 0;
    if (done) {
        GetExitCodeThread(thread, &given);
    } else {
        logf("Explorer has not answered within a second");
    }
    CloseHandle(thread);
    return given == 1;
}

/// Window procedure of an invisible window. A program without a window is ended without being told.
LRESULT CALLBACK endSessionProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_QUERYENDSESSION:
        logf("Windows asks whether the session may end");
        g_endSession.asked = true;
        return TRUE; // never in the way of a shutdown
    case WM_ENDSESSION:
        g_endSession.asked = false;
        if (!wp) {
            logf("the end of the Windows session was cancelled");
            g_endSession.cancelled = true;
            return 0;
        }
        logf("the Windows session ends");
        g_endSession.ended = true;
        forgetThisStart();
        if (g_endSession.hider && g_endSession.hider->hidden()) {
            const bool known = g_endSession.hider->stateKnown();
            const unsigned userState = g_endSession.hider->originalState();
            const bool explorer = kfenetre::explorer::explorerRunning();
            // The taskbar itself stays hidden: Explorer shows it at the next sign-in. The file stays for the next session if
            // the state could not be given back.
            // First its settings: Windows can end this program before a busy Explorer has answered.
            const bool written = known && kfenetre::explorer::TaskbarHider::writeAppBarState(userState);
            const bool restored = known && (explorer ? giveStateToExplorer(userState) : written);
            if (restored) {
                DeleteFileW(g_endSession.stateFile.c_str());
            }
            logf("the taskbar state is %s", !restored ? "kept for the next session" : explorer ? "back in Explorer" : "back in Explorer's settings");
        }
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

HWND createEndSessionWindow()
{
    WNDCLASSW wc{};
    wc.lpfnWndProc = endSessionProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"KFenetreSessionEnd";
    RegisterClassW(&wc);
    // Not HWND_MESSAGE: message-only windows do not get these messages. Never shown.
    return CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"KFenetre session", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
}

/// True from the start of a sign-out or shutdown until its end or its cancellation.
bool windowsSessionEnding()
{
    return g_endSession.asked || GetSystemMetrics(SM_SHUTTINGDOWN) != 0;
}

std::wstring stateDir()
{
    std::wstring d = envVar(L"LOCALAPPDATA") + L"\\kfenetre";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

/// <exe>\..\..\tools\launch-plasmashell.cmd (packaged), <exe>\launch-plasmashell.cmd, or the repo's tools\ dir.
std::wstring findLauncher(const SessionOptions &o)
{
    if (!o.launcher.empty()) {
        return widen(o.launcher);
    }
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::wstring dir = dirOf(exe);
    for (const wchar_t *rel : {L"\\..\\..\\tools\\launch-plasmashell.cmd", L"\\launch-plasmashell.cmd", L"\\..\\tools\\launch-plasmashell.cmd"}) {
        const std::wstring p = dir + rel;
        if (fileExists(p)) {
            return p;
        }
    }
    return {};
}

std::string readTextFile(const std::wstring &path)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return {};
    }
    std::string data;
    char buf[16384];
    DWORD got = 0;
    while (data.size() < (4u << 20) && ReadFile(file, buf, static_cast<DWORD>(sizeof(buf)), &got, nullptr) && got > 0) {
        data.append(buf, got);
    }
    CloseHandle(file);
    return data;
}

/// First language of Windows ("de-DE"), the one that tools\language.cmd takes from "Languages" of the user profile.
std::string windowsLanguage()
{
    wchar_t buf[256] = {};
    DWORD size = static_cast<DWORD>(sizeof(buf) - sizeof(wchar_t)); // bytes; the last character stays 0
    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\International\\User Profile", L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, buf, &size) != ERROR_SUCCESS) {
        return {};
    }
    return narrow(buf); // up to the first end of string: the first language
}

/// Gives tools\language.cmd the two values of Windows that it needs. Without them it starts ten programs to read them, which
/// takes more than four seconds right after sign-in.
void setLanguageVariables()
{
    SetEnvironmentVariableW(L"KFENETRE_WINDOWS_LANGUAGE", widen(windowsLanguage()).c_str());
    wchar_t locale[32] = {}; // "0000040C"
    DWORD size = static_cast<DWORD>(sizeof(locale));
    const bool known = RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\International", L"Locale", RRF_RT_REG_SZ, nullptr, locale, &size) == ERROR_SUCCESS;
    SetEnvironmentVariableW(L"KFENETRE_WINDOWS_LCID", known ? locale : nullptr);
}

/// The text of a message box in the language of the user. The program has no Qt and no KI18n, so that it still shows its
/// message when those are damaged: the texts are in a plain UTF-8 file next to the program (bin\data\kfenetre), made by
/// tools/update-translations.py from po/*/kfenetre.po. The language is chosen by the rules of tools\language.cmd. If anything
/// is missing or wrong, the English text of the program is used.
std::wstring translate(const char *context, const char *english)
{
    try {
        static bool loaded = false;
        static kfenetre::SessionMessages messages;
        static std::vector<std::string> languages;
        if (!loaded) {
            loaded = true;
            wchar_t exe[MAX_PATH] = {};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            messages = kfenetre::SessionMessages::parse(readTextFile(dirOf(exe) + L"\\data\\kfenetre\\session-messages.txt"));
            kfenetre::LanguageSources sources;
            sources.plasmaLocale = readTextFile(envVar(L"LOCALAPPDATA") + L"\\plasma-localerc");
            sources.languageVariable = narrow(envVar(L"LANGUAGE"));
            sources.languageVariableStale = !envVar(L"KFENETRE_LANGUAGE_SET").empty();
            sources.windowsLanguage = windowsLanguage();
            languages = kfenetre::preferredLanguages(sources);
        }
        const std::string key = kfenetre::messageKey(context);
        const std::string text = messages.find(languages, key);
        logf("message %s: %s", key.c_str(), text.empty() ? "English" : "translated");
        if (!text.empty()) {
            return widen(text);
        }
    } catch (...) {
        // fall through to English
    }
    return widen(english);
}

// Marks a text for tools/update-translations.py (it looks for this name, like for i18nc in the other programs).
// The context starts with the key of the message and a colon, then tells the translators where the text is shown.
#define kfI18nc translate

std::wstring processPath(HANDLE process)
{
    std::wstring path(32768, L'\0');
    DWORD n = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process, 0, path.data(), &n)) {
        return {};
    }
    path.resize(n);
    return path;
}

std::vector<DWORD> jobProcessIds(HANDLE job)
{
    for (size_t capacity = 256; capacity <= 65536; capacity *= 4) {
        // JOBOBJECT_BASIC_PROCESS_ID_LIST is a header followed by a variable number of ids.
        const size_t bytes = sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) + capacity * sizeof(ULONG_PTR);
        std::vector<ULONG_PTR> buffer(bytes / sizeof(ULONG_PTR) + 1);
        auto *list = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST *>(buffer.data());
        if (QueryInformationJobObject(job, JobObjectBasicProcessIdList, list, static_cast<DWORD>(bytes), nullptr)) {
            std::vector<DWORD> ids;
            for (DWORD i = 0; i < list->NumberOfProcessIdsInList; ++i) {
                ids.push_back(static_cast<DWORD>(list->ProcessIdList[i]));
            }
            return ids;
        }
        if (GetLastError() != ERROR_MORE_DATA) {
            break;
        }
    }
    return {};
}

struct Shell {
    HANDLE job = nullptr;
    HANDLE process = nullptr;
    std::string runtimeBin; ///< Directory of Plasma's own programs.

    bool start(const std::wstring &launcher)
    {
        job = CreateJobObjectW(nullptr, nullptr);
        if (!job) {
            logf("could not create the Plasma job (%lu)", GetLastError());
            return false;
        }
        setLanguageVariables();
        std::wstring cmd = L"cmd.exe /c \"\"" + launcher + L"\"\"";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_BREAKAWAY_FROM_JOB, nullptr,
                            dirOf(launcher).c_str(), &si, &pi)) {
            // some parents forbid breakaway: retry without
            if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, dirOf(launcher).c_str(), &si, &pi)) {
                logf("CreateProcess failed (%lu): %s", GetLastError(), narrow(cmd).c_str());
                CloseHandle(job);
                job = nullptr;
                return false;
            }
        }
        if (!AssignProcessToJobObject(job, pi.hProcess)) {
            logf("could not assign the shell launcher to its job (%lu)", GetLastError());
            TerminateProcess(pi.hProcess, 1);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            CloseHandle(job);
            job = nullptr;
            return false;
        }
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        process = pi.hProcess;
        logf("started shell launcher pid %lu", pi.dwProcessId);
        return true;
    }

    /// Returns an open handle to this program of the job, if it has started.
    HANDLE processNamed(const wchar_t *name) const
    {
        if (!job) {
            return nullptr;
        }
        for (const DWORD id : jobProcessIds(job)) {
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, id);
            if (!h) {
                continue;
            }
            BOOL inJob = FALSE;
            if (IsProcessInJob(h, job, &inJob) && inJob && WaitForSingleObject(h, 0) == WAIT_TIMEOUT) {
                const std::wstring path = processPath(h);
                const auto separator = path.find_last_of(L"\\/");
                if (separator != std::wstring::npos && lstrcmpiW(path.c_str() + separator + 1, name) == 0) {
                    return h;
                }
            }
            CloseHandle(h);
        }
        return nullptr;
    }

    /// Paths of the running processes that must all be there for Plasma to work.
    std::vector<std::string> lastingProcesses() const
    {
        std::vector<std::string> paths;
        if (!job) {
            return paths;
        }
        for (const DWORD id : jobProcessIds(job)) {
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, id);
            if (!h) {
                continue;
            }
            if (WaitForSingleObject(h, 0) != WAIT_OBJECT_0) {
                std::string path = narrow(processPath(h));
                if (kfenetre::isLastingProcess(path)) {
                    paths.push_back(std::move(path));
                }
            }
            CloseHandle(h);
        }
        return paths;
    }

    /// Stops the launcher, plasmashell, tray and global-shortcut host. Apps opened from Plasma stay open, and so do
    /// the services shared with KDE apps while one of those is running. Without their message bus, these are of no use.
    void stopShell(bool messageBusLost = false)
    {
        if (g_endSession.ended) {
            // Windows ends all of them, and waits for this program meanwhile: after five seconds it counts as holding up the shutdown.
            return;
        }
        if (process) {
            TerminateProcess(process, 1); // first, so that it cannot start anything else
            WaitForSingleObject(process, 2000);
        }
        if (job) {
            // Twice: a process may have been starting while the first pass ran.
            stopJobProcesses(messageBusLost);
            const size_t left = stopJobProcesses(messageBusLost);
            if (left > 0) {
                logf("left %zu process(es) started from Plasma running", left);
            }
            CloseHandle(job); // no kill-on-close limit: the remaining apps are unaffected
            job = nullptr;
        }
        if (process) {
            CloseHandle(process);
            process = nullptr;
        }
    }

private:
    /// One pass over the job. Returns how many processes were left running.
    size_t stopJobProcesses(bool messageBusLost)
    {
        struct Entry {
            HANDLE handle;
            SessionProcess kind;
            bool needsMessageBus;
        };
        std::vector<Entry> entries;
        for (const DWORD id : jobProcessIds(job)) {
            HANDLE h = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, id);
            if (!h) {
                continue; // already gone, or not ours to stop
            }
            // The id may have been reused since the job was listed.
            BOOL inJob = FALSE;
            if (!IsProcessInJob(h, job, &inJob) || !inJob || WaitForSingleObject(h, 0) == WAIT_OBJECT_0) {
                CloseHandle(h);
                continue;
            }
            const std::string path = narrow(processPath(h));
            entries.push_back({h, kfenetre::classifySessionProcess(path, runtimeBin), !kfenetre::worksWithoutMessageBus(path)});
        }
        const bool kdeAppOpen = std::any_of(entries.begin(), entries.end(), [](const Entry &e) {
            return e.kind == SessionProcess::KdeApp;
        });
        // Stop the helper watchdog first. The next pass also catches any child it just started.
        std::stable_partition(entries.begin(), entries.end(), [](const Entry &e) {
            return e.kind == SessionProcess::ShellLauncher;
        });
        size_t left = 0;
        for (const Entry &e : entries) {
            if (e.kind == SessionProcess::ShellLauncher || e.kind == SessionProcess::Shell || (e.kind == SessionProcess::Support && (!kdeAppOpen || (messageBusLost && e.needsMessageBus)))) {
                TerminateProcess(e.handle, 1);
                WaitForSingleObject(e.handle, 2000);
            } else {
                ++left;
            }
            CloseHandle(e.handle);
        }
        return left;
    }
};

/// Directory of Plasma's programs: <install>\runtime\bin when packaged, otherwise %CRAFTROOT%\bin.
/// Same rule as launch-plasmashell.cmd.
std::string findRuntimeBin(const std::wstring &launcher)
{
    wchar_t full[MAX_PATH * 2] = {};
    const std::wstring packaged = dirOf(launcher) + L"\\..\\runtime\\bin";
    const DWORD n = GetFullPathNameW(packaged.c_str(), static_cast<DWORD>(std::size(full)), full, nullptr);
    if (n > 0 && n < std::size(full) && fileExists(std::wstring(full) + L"\\plasmashell.exe")) {
        return narrow(full);
    }
    const std::wstring craftRoot = envVar(L"CRAFTROOT");
    return narrow((craftRoot.empty() ? std::wstring(L"C:\\CraftRoot") : craftRoot) + L"\\bin");
}

/// Ends Plasma's own programs in this logon session. They are still there when an earlier kfenetre-session was killed: a second
/// Plasma would then run beside the first one. Programs that the user opened from Plasma stay open.
void endLeftPrograms(const std::string &runtimeBin)
{
    DWORD windowsSession = 0;
    const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (list == INVALID_HANDLE_VALUE || !ProcessIdToSessionId(GetCurrentProcessId(), &windowsSession)) {
        logf("could not look for programs of an earlier session (%lu)", GetLastError());
        if (list != INVALID_HANDLE_VALUE) {
            CloseHandle(list);
        }
        return;
    }
    std::vector<HANDLE> launchers; // first, so that they do not start the others again
    std::vector<HANDLE> programs;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(list, &entry); more; more = Process32NextW(list, &entry)) {
        DWORD session = 0;
        if (entry.th32ProcessID == GetCurrentProcessId() || !ProcessIdToSessionId(entry.th32ProcessID, &session) || session != windowsSession) {
            continue;
        }
        const HANDLE h = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, entry.th32ProcessID);
        if (!h) {
            continue; // already gone, or not ours to stop
        }
        switch (kfenetre::classifySessionProcess(narrow(processPath(h)), runtimeBin)) {
        case SessionProcess::ShellLauncher: launchers.push_back(h); break;
        case SessionProcess::Shell: programs.push_back(h); break;
        default: CloseHandle(h);
        }
    }
    CloseHandle(list);
    unsigned ended = 0;
    for (const auto &group : {launchers, programs}) {
        for (const HANDLE h : group) {
            if (TerminateProcess(h, 1)) {
                WaitForSingleObject(h, 2000);
                ++ended;
            }
            CloseHandle(h);
        }
    }
    if (ended > 0) {
        logf("ended %u program(s) that an earlier session left behind", ended);
    }
}

/// Reads a number from a file. False if there is no usable file.
bool readNumber(const std::wstring &path, unsigned *number)
{
    FILE *f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"r") != 0 || !f) {
        return false;
    }
    char line[32] = {};
    const bool got = std::fgets(line, static_cast<int>(sizeof(line)), f) != nullptr;
    std::fclose(f);
    if (!got || line[0] < '0' || line[0] > '9') {
        return false;
    }
    *number = static_cast<unsigned>(std::strtoul(line, nullptr, 10));
    return true;
}

/// Reads the AppBar state that a Hidden Mode session wrote. False if there is no usable file.
bool readTaskbarState(const std::wstring &path, unsigned *state)
{
    const bool got = readNumber(path, state);
    *state &= 3u; // bit0 auto-hide, bit1 always-on-top
    return got;
}

bool writeNumber(const std::wstring &path, unsigned number)
{
    FILE *f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"w") != 0 || !f) {
        return false;
    }
    std::fprintf(f, "%u\n", number);
    std::fclose(f);
    return true;
}

SessionToken readSessionToken()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return SessionToken::Unknown;
    }
    TOKEN_ELEVATION_TYPE type{};
    DWORD size = 0;
    const BOOL gotType = GetTokenInformation(token, TokenElevationType, &type, static_cast<DWORD>(sizeof(type)), &size);
    CloseHandle(token);
    if (!gotType) {
        return SessionToken::Unknown;
    }
    switch (type) {
    case TokenElevationTypeDefault: return SessionToken::Default;
    case TokenElevationTypeFull: return SessionToken::Full;
    case TokenElevationTypeLimited: return SessionToken::Limited;
    default: return SessionToken::Unknown;
    }
}

bool checkSessionElevation()
{
    const SessionToken token = readSessionToken();
    if (kfenetre::canStartSession(token)) {
        return true;
    }
    const std::wstring message = token == SessionToken::Full
        ? kfI18nc("session/started-as-administrator: Error box when KFenetre was started with administrator rights (Run as administrator).",
                  "KFenetre was started as administrator, so every program opened from Plasma would have administrator rights too.\n\n"
                  "Start it from the Start Menu instead.")
        : kfI18nc("session/rights-unknown: Error box when Windows does not tell whether KFenetre has administrator rights.",
                  "Windows did not say whether KFenetre has administrator rights, so it did not start.\n\n"
                  "Try again from the Start Menu.");
    MessageBoxW(nullptr, message.c_str(), L"KFenetre", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return false;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    int argc = 0;
    LPWSTR *argvW = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> args;
    for (int i = 1; argvW && i < argc; ++i) {
        args.push_back(narrow(argvW[i]));
    }
    if (argvW) {
        LocalFree(argvW);
    }

    const bool launcherShell = args.size() == 1 && args.front() == "--run-launcher-shell";
    SessionOptions opts = launcherShell ? SessionOptions{} : SessionOptions::parse(args);
    if (opts.help || !opts.error.empty()) {
        const std::wstring msg = opts.error.empty() ? L"kfenetre-session [--mode hybrid|hidden] [--launcher <launch-plasmashell.cmd>] "
                                                      L"[--max-crashes N] [--window SECONDS] [--autostart]\n\nRecovery hotkey: Ctrl+Alt+Shift+E"
                                                    : widen(opts.error);
        MessageBoxW(nullptr, msg.c_str(), L"kfenetre-session", opts.error.empty() ? MB_OK : MB_OK | MB_ICONERROR);
        return opts.error.empty() ? 0 : 2;
    }

    if (!checkSessionElevation()) {
        return 8;
    }
    if (launcherShell) {
        ExitProcess(kfenetre::runLauncherShell());
    }

    const std::wstring state = stateDir();
    const std::wstring logPath = state + L"\\session.log";
    g_log = _wfsopen(logPath.c_str(), L"a", _SH_DENYNO); // can be read while the session runs

    if (!opts.modeGiven && kfenetre::SessionConfig::hybrid()) {
        opts.mode = SessionOptions::Mode::Hybrid;
    }

    // One session per desktop. A second one would take the taskbar that the first one hid for the user's own
    // setting, remove the first one's recovery file and start a second Plasma. "Local\\" = this logon session only,
    // so each user keeps a session of their own with fast user switching. The handle is held until the process ends.
    const HANDLE single = CreateMutexW(nullptr, FALSE, L"Local\\KFenetreSession");
    if (!single) {
        logf("could not create the session mutex (%lu)", GetLastError());
        return 6;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        logf("another kfenetre-session is already running in this logon session: leaving");
        return 6;
    }

    const std::wstring failuresFile = state + L"\\failed-starts.txt";
    unsigned failures = 0;
    readNumber(failuresFile, &failures);
    const StartGuard guard(failures);
    if (opts.autostart && !guard.mayStartAtSignIn()) {
        logf("the last %u starts failed: not starting at sign-in", failures);
        unsigned taskbarState = 0;
        const std::wstring taskbarFile = state + L"\\taskbar-state.txt";
        if (readTaskbarState(taskbarFile, &taskbarState)) { // the last one was killed while the taskbar was hidden
            kfenetre::explorer::TaskbarHider::applyAppBarState(taskbarState);
            kfenetre::explorer::TaskbarHider::showAll();
            DeleteFileW(taskbarFile.c_str());
        }
        CloseHandle(single); // the message must not block a start from the Start Menu
        MessageBoxW(nullptr,
                    kfI18nc("session/failed-starts: Message box when Windows signs in and KFenetre does not start, because its last three starts failed. "
                            "The Start Menu entry is called KFenetre (Start Plasma).",
                            "KFenetre did not start, because its last three starts failed.\n\n"
                            "To try again, start it from the Start Menu. If it runs for two minutes, it starts at sign-in again.")
                        .c_str(),
                    L"KFenetre", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
        return 7;
    }
    writeNumber(failuresFile, guard.whileStarting());
    g_endSession.failuresFile = failuresFile;
    g_endSession.failuresAfterNormalEnd = guard.afterNormalEnd();
    const std::wstring launcher = findLauncher(opts);
    if (launcher.empty() || !fileExists(launcher)) {
        logf("launch-plasmashell.cmd not found");
        if (!opts.autostart) {
            MessageBoxW(nullptr,
                        kfI18nc("session/launcher-missing: Error box of the session program when its start script is missing. Keep the file name "
                                "launch-plasmashell.cmd, the option --launcher and <path> as they are.",
                                "launch-plasmashell.cmd not found. Pass --launcher <path>.")
                            .c_str(),
                        L"kfenetre-session", MB_OK | MB_ICONERROR);
        }
        return 3;
    }

    const bool hide = opts.mode == SessionOptions::Mode::Hidden;
    SetEnvironmentVariableW(L"KFENETRE_MODE", hide ? L"hidden" : L"hybrid");
    SetEnvironmentVariableW(L"KFENETRE_SESSION_ID", std::to_wstring(GetCurrentProcessId()).c_str()); // for the launcher, see SessionWatch
    const std::wstring stopFlag = state + L"\\stop-session.flag";
    kfenetre::RecoveryFile::remove(state);
    DeleteFileW(stopFlag.c_str());

    // The recovery hotkey must work no matter what the shell is doing.
    const bool hotkey = RegisterHotKey(nullptr, kHotkeyId, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, 'E') != 0;
    logf("session start (%s mode), hotkey %s, launcher %s", hide ? "hidden" : "hybrid", hotkey ? "Ctrl+Alt+Shift+E" : "UNAVAILABLE",
         narrow(launcher).c_str());

    // Windows ends programs from the highest level (normal programs: 0x280) to the lowest (Explorer). Being among the last
    // means that a program with unsaved work can cancel the shutdown before we do anything, and that Explorer still
    // runs when we restore its taskbar.
    SetProcessShutdownParameters(0x100, 0);
    const HWND endSessionWindow = createEndSessionWindow();
    if (!endSessionWindow) {
        logf("no end-of-session window (%lu): the taskbar will not be restored at sign-out", GetLastError());
    }

    kfenetre::explorer::TaskbarHider hider;
    kfenetre::explorer::LostWindows lostWindows;
    const std::wstring stateFile = state + L"\\taskbar-state.txt"; // lets kfenetre-ctl restore the right AppBar state
    g_endSession.hider = &hider;
    g_endSession.stateFile = stateFile;
    // The file is still there when an earlier session was killed, or the PC lost power, while the taskbars were
    // hidden. Auto-hide is then still switched on, so the state in the file is the user's own and the current
    // state is not.
    unsigned leftState = 0;
    const bool haveLeftState = readTaskbarState(stateFile, &leftState);
    bool stateSaved = false;
    bool restorePending = haveLeftState;
    const auto restoreLeftTaskbar = [&]() {
        if (restorePending && kfenetre::explorer::TaskbarHider::applyAppBarState(leftState)) {
            logf("restored the taskbar state (%u) that an earlier Hidden Mode session left behind", leftState);
            kfenetre::explorer::TaskbarHider::showAll();
            DeleteFileW(stateFile.c_str());
            restorePending = false;
        }
    };
    restoreLeftTaskbar();
    const auto hideTaskbar = [&]() {
        logf("hiding the Windows taskbar");
        if (restorePending) {
            logf("taking the user's taskbar state (%u) from an earlier session that did not restore it", leftState);
            restorePending = false;
            hider.hide(leftState);
        } else {
            hider.hide();
        }
        if (hider.stateKnown()) {
            stateSaved = writeNumber(stateFile, hider.originalState());
        }
    };

    WatchdogPolicy policy(opts.maxCrashes, std::chrono::seconds(opts.windowSeconds));
    Shell shell;
    shell.runtimeBin = findRuntimeBin(launcher);
    int exitCode = 0;
    bool stop = false;
    const char *reason = "shell exited";
    bool emergency = false; // hotkey, recovery file, crash loop: show Explorer's taskbar no matter what

    /// Handles messages, the hotkey and the recovery file; sets `stop` when the session has to end.
    const auto handleRequests = [&]() {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_HOTKEY && m.wParam == kHotkeyId) {
                logf("recovery hotkey pressed");
                reason = "recovery hotkey";
                stop = true;
                emergency = true;
            }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (kfenetre::RecoveryFile::exists(state)) {
            logf("recovery file found");
            reason = "recovery file";
            stop = true;
            emergency = true;
        } else if (!stop && !windowsSessionEnding() && fileExists(stopFlag)) {
            logf("normal stop flag found");
            reason = "normal stop flag";
            stop = true;
        }
        if (g_endSession.ended) {
            reason = "end of the Windows session";
            stop = true;
        }
    };

    endLeftPrograms(shell.runtimeBin);
    while (!stop) {
        if (!shell.start(launcher)) {
            reason = "could not start the shell";
            exitCode = 4;
            break;
        }
        const auto startedAt = std::chrono::steady_clock::now();
        HANDLE plasma = nullptr;
        HANDLE messageBus = nullptr;
        auto goodStart = startedAt;
        DWORD code = 0;
        bool shellExited = false;
        bool endingSeen = false;
        bool checkAfterCancel = false;
        bool messageBusLost = false;
        kfenetre::PanelWait panelWait;
        std::vector<std::string> lasting; // what ran before Windows started to end the session
        auto nextLook = startedAt + std::chrono::seconds(15);
        for (;;) {
            const DWORD w = MsgWaitForMultipleObjects(1, &shell.process, FALSE, 500, QS_ALLINPUT);
            handleRequests();
            if (stop) {
                break;
            }
            if (w == WAIT_OBJECT_0) {
                GetExitCodeProcess(shell.process, &code);
                shellExited = true;
                break;
            }
            const auto now = std::chrono::steady_clock::now();
            if (opts.launcher.empty() && !plasma && !windowsSessionEnding()) {
                plasma = shell.processNamed(L"plasmashell.exe");
                messageBus = plasma ? shell.processNamed(L"dbus-daemon.exe") : nullptr;
                goodStart = now;
            }
            if (!g_endSession.failuresFile.empty() && !windowsSessionEnding()) {
                // A custom launcher can stand in for Plasma, for example in the start-guard test.
                const bool running = !opts.launcher.empty() || (plasma && WaitForSingleObject(plasma, 0) == WAIT_TIMEOUT);
                if (running && StartGuard::isGood(now - goodStart)
                    && (DeleteFileW(failuresFile.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND)) {
                    g_endSession.failuresFile.clear();
                }
            }
            if (!windowsSessionEnding()) {
                restoreLeftTaskbar();
                if (hide && !hider.hidden()) {
                    const auto windows = kfenetre::explorer::plasmaWindows(plasma ? GetProcessId(plasma) : 0);
                    // Nothing is known about the windows of a custom launcher.
                    if (!opts.launcher.empty() || panelWait.ready(now, windows.panel, windows.any)) {
                        hideTaskbar();
                    }
                }
                hider.tick(); // also hides the taskbar of a screen that was added meanwhile
                if (const int moved = lostWindows.tick()) {
                    logf("moved %d window(s) from the place of a screen that is gone", moved);
                }
                if (hide && !stateSaved && hider.stateKnown()) {
                    stateSaved = writeNumber(stateFile, hider.originalState()); // Explorer started after us
                }
            }

            // A shutdown that is cancelled halfway may have ended a part of Plasma, such as D-Bus or the tray.
            if (windowsSessionEnding()) {
                endingSeen = true;
            } else if (endingSeen || g_endSession.cancelled) {
                logf("the session goes on");
                endingSeen = false;
                g_endSession.cancelled = false;
                nextLook = now + std::chrono::seconds(3); // processes that were ending are gone by then
                checkAfterCancel = true;
            } else if (now >= nextLook) {
                nextLook = now + std::chrono::seconds(10);
                std::vector<std::string> running = shell.lastingProcesses();
                if (checkAfterCancel && kfenetre::lostProcess(lasting, running)) {
                    logf("the cancelled shutdown ended a part of Plasma");
                    break;
                }
                checkAfterCancel = false;
                lasting = std::move(running);
            }
            // The next program that needs a message bus starts a new one, but Plasma stays connected to the one that is gone.
            if (messageBus && !windowsSessionEnding() && !endingSeen && !checkAfterCancel && WaitForSingleObject(messageBus, 0) == WAIT_OBJECT_0) {
                logf("the message bus has ended");
                messageBusLost = true;
                code = ERROR_BROKEN_PIPE;
                break;
            }
        }
        for (const HANDLE process : {plasma, messageBus}) {
            if (process) {
                CloseHandle(process);
            }
        }
        // Windows may end the launcher before it tells us that the session ends: wait a moment before calling it a crash.
        const auto graceEnd = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (code != 0 && !stop && !windowsSessionEnding() && std::chrono::steady_clock::now() < graceEnd) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 200, QS_ALLINPUT);
            handleRequests();
        }
        if (stop) {
            shell.stopShell();
            break;
        }
        if ((!shellExited && !messageBusLost) || windowsSessionEnding() || endingSeen || g_endSession.cancelled || checkAfterCancel) {
            // Not a crash. Wait until Windows ends us, or start Plasma again if the shutdown is cancelled.
            if (shellExited) {
                logf("Plasma ended with the Windows session");
            }
            while (!stop && windowsSessionEnding()) {
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 500, QS_ALLINPUT);
                handleRequests();
            }
            g_endSession.cancelled = false;
            shell.stopShell();
            if (stop) {
                break;
            }
            logf("starting Plasma again after a cancelled shutdown");
            continue;
        }
        shell.stopShell(messageBusLost); // clean up tray / global-shortcut host left behind by the launcher
        const auto upMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startedAt).count();
        logf("shell exited with code 0x%lX after %lld ms", code, static_cast<long long>(upMs));
        if (code == 0) {
            reason = "shell quit normally";
            break; // the user closed Plasma on purpose
        }
        if (policy.onCrash(std::chrono::steady_clock::now()) == WatchdogPolicy::Action::FallbackToExplorer) {
            logf("%zu crashes within %d s: falling back to Explorer", opts.maxCrashes, opts.windowSeconds);
            reason = "crash loop";
            exitCode = 5;
            emergency = true;
            break;
        }
        logf("restarting the shell after a crash");
    }

    logf("ending session: %s", reason);
    if (!emergency && exitCode == 0) {
        forgetThisStart();
    }
    if (g_endSession.ended) {
        // Already restored. Do not start Explorer or wait for anything: Windows is ending every program.
        if (g_log) {
            std::fclose(g_log);
        }
        return 0;
    }
    const bool userStateKnown = hider.stateKnown();
    const unsigned userState = hider.originalState();
    const bool explorerWasRunning = kfenetre::explorer::explorerRunning();
    if (emergency) {
        hider.forceRestore();
    } else {
        hider.restore();
    }
    const bool explorerOk = kfenetre::explorer::ensureExplorerRunning();
    logf("explorer %s", explorerOk ? "running" : "NOT running");
    restoreLeftTaskbar(); // Hidden Mode ended before Plasma had a panel, or Explorer was not running
    if (hide && explorerOk && !explorerWasRunning) {
        // Explorer had to be started: it read "auto-hide" from its settings, and the restore above had no
        // taskbar to talk to. Its taskbars, one per screen, are new windows too.
        if (userStateKnown) {
            kfenetre::explorer::TaskbarHider::applyAppBarState(userState);
        }
        kfenetre::explorer::TaskbarHider::showAll();
    }
    kfenetre::RecoveryFile::remove(state);
    DeleteFileW(stopFlag.c_str());
    if (hide) {
        if (explorerOk && !restorePending) {
            DeleteFileW(stateFile.c_str());
        } else if (userStateKnown) {
            logf("keeping taskbar-state.txt: the user's taskbar state could not be given back to Explorer");
        }
    }
    if (hotkey) {
        UnregisterHotKey(nullptr, kHotkeyId);
    }
    if (g_log) {
        std::fclose(g_log);
    }
    return exitCode;
}
