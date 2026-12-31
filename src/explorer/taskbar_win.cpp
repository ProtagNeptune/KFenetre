// SPDX-License-Identifier: GPL-2.0-or-later
#include "taskbar.h"

#ifdef _WIN32

#include <windows.h>
#include <shellapi.h>

#include <cwchar>
#include <initializer_list>

namespace kfenetre::explorer
{
namespace
{
constexpr wchar_t kOwnTrayTitle[] = L"KFenetreTray";
/// tick() runs every 500 ms: wait this many ticks before talking to a taskbar that has just appeared,
/// so that Explorer has finished starting.
constexpr int kNewTaskbarTicks = 6;

/// Shell_TrayWnd is the taskbar of the main screen, Shell_SecondaryTrayWnd the one of every other screen.
template<typename F>
void eachExplorerTaskbar(F &&f)
{
    for (const wchar_t *cls : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
        HWND h = nullptr;
        while ((h = FindWindowExW(nullptr, h, cls, nullptr)) != nullptr) {
            wchar_t title[64] = {};
            GetWindowTextW(h, title, 64);
            if (wcscmp(title, kOwnTrayTitle) != 0) {
                f(h);
            }
        }
    }
}

HWND primaryExplorerTaskbar()
{
    HWND found = nullptr;
    eachExplorerTaskbar([&](HWND h) {
        wchar_t cls[32] = {};
        GetClassNameW(h, cls, 32);
        if (!found && wcscmp(cls, L"Shell_TrayWnd") == 0) {
            found = h;
        }
    });
    return found;
}

unsigned appBarState()
{
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    return static_cast<unsigned>(SHAppBarMessage(ABM_GETSTATE, &abd));
}

void setAppBarState(unsigned state)
{
    HWND taskbar = primaryExplorerTaskbar();
    if (!taskbar) {
        return; // no Explorer taskbar: nothing would receive the state
    }
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    abd.hWnd = taskbar;
    abd.lParam = static_cast<LPARAM>(state);
    SHAppBarMessage(ABM_SETSTATE, &abd);
}
} // namespace

void TaskbarHider::applyAppBarState(unsigned state)
{
    // Hiding only ever adds auto-hide. If it is off now, the taskbar was already put back (or the user
    // changed the setting since): a state saved earlier is out of date and must not overwrite that.
    if (!primaryExplorerTaskbar() || !(appBarState() & ABS_AUTOHIDE)) {
        return;
    }
    setAppBarState(state);
}

void TaskbarHider::showAll()
{
    eachExplorerTaskbar([](HWND h) {
        ShowWindow(h, SW_SHOWNA);
    });
}

void TaskbarHider::applyAutoHide()
{
    // The auto-hide state is one setting for the taskbars of all screens; it goes through the main one.
    HWND taskbar = primaryExplorerTaskbar();
    if (!taskbar) {
        return;
    }
    if (!m_stateKnown) {
        m_originalState = appBarState(); // bit0 = auto-hide, bit1 = always-on-top
        m_stateKnown = true;
    }
    setAppBarState(m_originalState | ABS_AUTOHIDE);
    m_appliedTo = taskbar;
    m_pendingTicks = 0;
}

void TaskbarHider::hide()
{
    m_hidden = true;
    applyAutoHide();
    tick();
}

void TaskbarHider::hide(unsigned userState)
{
    if (!m_hidden) {
        // Auto-hide is off now: somebody put the taskbar back since, so the saved state is out of date.
        const bool outdated = primaryExplorerTaskbar() && !(appBarState() & ABS_AUTOHIDE);
        if (!outdated) {
            m_originalState = userState;
            m_stateKnown = true;
        }
    }
    hide();
}

void TaskbarHider::tick()
{
    if (!m_hidden) {
        return;
    }
    // Every screen has its own taskbar window, and Explorer makes a new one when a screen is added.
    eachExplorerTaskbar([](HWND h) {
        if (IsWindowVisible(h)) {
            ShowWindow(h, SW_HIDE);
        }
    });
    // Explorer started late or was restarted: its new taskbar has not been told to auto-hide, so it would
    // keep its strip of every screen reserved.
    HWND taskbar = primaryExplorerTaskbar();
    if (taskbar && taskbar != m_appliedTo) {
        if (++m_pendingTicks >= kNewTaskbarTicks) {
            applyAutoHide();
        }
    } else {
        m_pendingTicks = 0;
    }
}

void TaskbarHider::restore()
{
    if (m_hidden) {
        forceRestore();
    }
}

void TaskbarHider::forceRestore()
{
    if (m_hidden && m_stateKnown) {
        setAppBarState(m_originalState);
    }
    showAll();
    m_hidden = false;
    m_stateKnown = false; // m_originalState stays readable for the caller
    m_appliedTo = nullptr;
    m_pendingTicks = 0;
}

bool explorerRunning()
{
    return primaryExplorerTaskbar() != nullptr;
}

bool ensureExplorerRunning()
{
    if (explorerRunning()) {
        return true;
    }
    wchar_t cmd[] = L"explorer.exe";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    for (int i = 0; i < 100; ++i) { // up to ~10 s for the taskbar window to appear
        if (explorerRunning()) {
            return true;
        }
        Sleep(100);
    }
    return explorerRunning();
}

} // namespace kfenetre::explorer

#endif
