// SPDX-License-Identifier: GPL-2.0-or-later
#include "launchershell_win.h"

#include "hiddenwindows_win.h"
#include "launchpolicy.h"
#include "sessionconfig_win.h"
#include "sessionmutex_win.h"

#include <chrono>
#include <cstdio>
#include <iterator>
#include <string>

namespace kfenetre
{
namespace
{
using Clock = HelperRetry::Clock;
using namespace std::chrono_literals;

bool shutdownAsked = false;
bool shutdownConfirmed = false;
bool optionChanged = false; ///< kfenetre-options switched the window manager on or off

LRESULT CALLBACK launcherWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message) {
    case WM_QUERYENDSESSION:
        shutdownAsked = true;
        return TRUE;
    case WM_ENDSESSION:
        shutdownAsked = false;
        shutdownConfirmed = wParam != FALSE;
        return 0;
    default:
        if (message == SessionConfig::windowManagerMessage()) {
            optionChanged = true;
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

bool sessionEnding()
{
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        DispatchMessageW(&message);
    }
    return shutdownAsked || shutdownConfirmed || GetSystemMetrics(SM_SHUTTINGDOWN) != 0;
}

HANDLE startProgram(const std::wstring &bin, const wchar_t *name, const wchar_t *args)
{
    const std::wstring path = bin + name;
    std::wstring command = L"\"" + path + L"\"" + args;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        std::fprintf(stderr, "%ls%ls: CreateProcess failed (%lu)\n", name, args, GetLastError());
        return nullptr;
    }
    CloseHandle(process.hThread);
    return process.hProcess;
}

struct Helper {
    const wchar_t *name;
    const wchar_t *args;
    const wchar_t *instance; ///< null: it finds out through D-Bus that another one runs, and ends
    HelperRetry retry;
    bool wanted = true;
    HANDLE process = nullptr;

    void tick(const std::wstring &bin, Clock::time_point now)
    {
        if (process && WaitForSingleObject(process, 0) == WAIT_OBJECT_0) {
            DWORD code = 0;
            GetExitCodeProcess(process, &code);
            std::fprintf(stderr, "%ls%ls exited with code 0x%lX\n", name, args, code);
            CloseHandle(process);
            process = nullptr;
            HiddenWindow::showAllSoon(); // kfenetre-wm may have left one behind
        }
        if (wanted && retry.mayStart(now, process != nullptr, sessionEnding()) && !(instance && sessionInstanceExists(instance))) {
            retry.recordStart(now);
            process = startProgram(bin, name, args);
        }
    }
};
} // namespace

DWORD runLauncherShell()
{
    if (!claimSessionInstance(L"Local\\KFenetreLauncherShell")) {
        return ERROR_ALREADY_EXISTS;
    }
    std::wstring bin(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, bin.data(), static_cast<DWORD>(bin.size()));
    if (length == 0 || length >= bin.size()) {
        return 1;
    }
    bin.resize(length);
    bin.resize(bin.find_last_of(L"\\/") + 1);

    // Ask this process before the helpers. Their exit during sign-out must not trigger a restart.
    SetProcessShutdownParameters(0x300, 0);
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = launcherWindowProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = L"KFenetreLauncherShell";
    if (!RegisterClassW(&windowClass)) {
        return 1;
    }
    const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, windowClass.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0,
                                         nullptr, nullptr, windowClass.hInstance, nullptr);
    if (!window) {
        return 1;
    }

    HiddenWindow::showAllSoon(); // in case the last session was ended while a window wobbled
    const auto now = Clock::now();
    const auto shellStart = now + 2s; // give the D-Bus watcher time to register before the tray host
    Helper helpers[] = {
        {L"kfenetre-globalaccel.exe", L"", kGlobalAccelInstance, HelperRetry(now)},
        {L"kfenetre-tray.exe", L" --watcher", kTrayWatcherInstance, HelperRetry(now)},
        {L"kfenetre-tray.exe", L"", kTrayHostInstance, HelperRetry(shellStart)},
        // Windows media sessions as MPRIS players, for the media widget
        {L"kfenetre-mprisbridge.exe", L"", nullptr, HelperRetry(shellStart)},
        // Sensors of the system monitor widgets. It measures only while a widget asks.
        {L"kfenetre-sysstats.exe", L"", nullptr, HelperRetry(shellStart)},
        // Off by default. It ends by itself when the user switches it off.
        {L"kfenetre-wm.exe", L"", kWindowManagerInstance, HelperRetry(shellStart)},
    };
    Helper &windowManager = helpers[std::size(helpers) - 1];
    for (Helper &helper : helpers) {
        helper.wanted = GetFileAttributesW((bin + helper.name).c_str()) != INVALID_FILE_ATTRIBUTES;
    }
    const bool hasWindowManager = windowManager.wanted;
    windowManager.wanted = hasWindowManager && SessionConfig::windowManager();
    HANDLE shell = nullptr;
    DWORD exitCode = 1;
    for (;;) {
        const bool ending = sessionEnding();
        if (shutdownConfirmed) {
            exitCode = 0;
            break;
        }
        if (shell && WaitForSingleObject(shell, 0) == WAIT_OBJECT_0) {
            GetExitCodeProcess(shell, &exitCode);
            break;
        }
        if (!ending) {
            const auto time = Clock::now();
            if (optionChanged) {
                optionChanged = false;
                windowManager.wanted = hasWindowManager && SessionConfig::windowManager();
                windowManager.retry = HelperRetry(time > shellStart ? time : shellStart);
            }
            for (auto &helper : helpers) {
                helper.tick(bin, time);
            }
            if (!shell && time >= shellStart && !sessionEnding()) {
                shell = startProgram(bin, L"plasmashell.exe", L"");
                if (!shell) {
                    break;
                }
            }
        }
        if (MsgWaitForMultipleObjectsEx(shell ? 1 : 0, shell ? &shell : nullptr, 250, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) {
            break;
        }
    }

    for (const auto &helper : helpers) {
        if (helper.process && !shutdownConfirmed) {
            TerminateProcess(helper.process, 1);
        }
    }
    for (const auto &helper : helpers) {
        if (helper.process) {
            if (!shutdownConfirmed) {
                WaitForSingleObject(helper.process, 2000);
            }
            CloseHandle(helper.process);
        }
    }
    HiddenWindow::showAllSoon(3000);
    if (shell) {
        CloseHandle(shell);
    }
    DestroyWindow(window);
    return exitCode;
}

} // namespace kfenetre
