// SPDX-License-Identifier: GPL-2.0-or-later
#include "taskbar.h"

#include "freearea.h"

#ifdef _WIN32

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include <vector>

namespace kfenetre::explorer
{
namespace
{
constexpr wchar_t kOwnTrayTitle[] = L"KFenetreTray";
/// tick() runs every 500 ms: wait this many ticks before talking to a taskbar that has just appeared,
/// so that Explorer has finished starting.
constexpr int kNewTaskbarTicks = 6;
/// For this many ticks after a change of the free area, maximized windows are put in their place again.
constexpr int kSettleTicks = 8;

/// Shell_TrayWnd is the taskbar of the main screen, Shell_SecondaryTrayWnd the one of every other screen.
/// All are found before the first one is changed: showing a taskbar puts it above the others, and with two of
/// them on other screens the search would find them in turn without end.
template<typename F>
void eachExplorerTaskbar(F &&f)
{
    std::vector<HWND> taskbars;
    for (const wchar_t *cls : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
        HWND h = nullptr;
        while ((h = FindWindowExW(nullptr, h, cls, nullptr)) != nullptr) {
            wchar_t title[64] = {};
            GetWindowTextW(h, title, 64);
            if (wcscmp(title, kOwnTrayTitle) != 0) {
                taskbars.push_back(h);
            }
        }
    }
    for (const HWND taskbar : taskbars) {
        f(taskbar);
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

/// Thickness of Plasma's panels at one edge of a screen. plasmashell writes it on its panel windows as
/// "KFenetrePanel" = thickness * 16 + edge (1 top, 2 bottom, 4 left, 8 right).
int panelThickness(HMONITOR monitor, int edge)
{
    struct Search {
        HMONITOR monitor;
        int edge;
        int thickness;
    } search{monitor, edge, 0};
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        auto &s = *reinterpret_cast<Search *>(lp);
        const auto value = static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(h, L"KFenetrePanel")));
        if (value > 0 && (value & 15) == s.edge && MonitorFromWindow(h, MONITOR_DEFAULTTONULL) == s.monitor && value / 16 > s.thickness) {
            s.thickness = value / 16;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.thickness;
}

/// Windows does not move maximized windows when the free area changes without a message. Explorer can change it at the
/// same moment, so each window gets its place from the free area as it is now and not from the size of the change.
void placeMaximizedWindows()
{
    EnumWindows([](HWND h, LPARAM) -> BOOL {
        RECT r{};
        if (!IsWindowVisible(h) || !IsZoomed(h) || IsIconic(h) || !GetWindowRect(h, &r)) {
            return TRUE;
        }
        HMONITOR monitor = MonitorFromWindow(h, MONITOR_DEFAULTTONULL);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (!monitor || !GetMonitorInfoW(monitor, &mi) || EqualRect(&r, &mi.rcMonitor)) {
            return TRUE; // a full-screen program stays where it is
        }
        const RECT &work = mi.rcWork;
        const Sides place = maximizedSides({r.left, r.top, r.right, r.bottom}, {work.left, work.top, work.right, work.bottom});
        if (place.left != r.left || place.top != r.top || place.right != r.right || place.bottom != r.bottom) {
            SetWindowPos(h, nullptr, place.left, place.top, place.right - place.left, place.bottom - place.top,
                         SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        }
        return TRUE;
    }, 0);
}

/// The free area of every screen, one after the other
std::vector<long> freeAreas()
{
    std::vector<long> areas;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM lp) -> BOOL {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(monitor, &mi)) {
            auto &list = *reinterpret_cast<std::vector<long> *>(lp);
            list.insert(list.end(), {mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom});
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&areas));
    return areas;
}

/// Windows 11 can only hide a taskbar at the bottom by itself. At another edge its strip stays out of the free area, and
/// maximized windows leave a gap. Without SPIF_SENDCHANGE, because Explorer answers that message by taking the strip
/// back. It also does so when a panel changes, so this is checked again on every tick. Explorer corrects the free area
/// when the taskbar is restored.
/// `visibleThickness`: of this taskbar before it was hidden. Plasma's panel can come first and is then placed next to the
/// taskbar. A taskbar at the bottom leaves its strip when it hides itself, but the panel's own strip stays where it was.
/// Returns true if the free area was changed.
bool releaseStrip(HWND taskbar, int visibleThickness)
{
    HMONITOR monitor = MonitorFromWindow(taskbar, MONITOR_DEFAULTTONULL);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT bar{};
    RECT shown{};
    if (!monitor || !GetMonitorInfoW(monitor, &mi) || !GetWindowRect(taskbar, &bar) || !IntersectRect(&shown, &bar, &mi.rcMonitor)) {
        return false;
    }
    const RECT &screen = mi.rcMonitor;
    const RECT before = mi.rcWork;
    RECT after = before;
    if (shown.right - shown.left >= shown.bottom - shown.top) {
        const int thickness = std::max<int>(shown.bottom - shown.top, visibleThickness);
        if (shown.top == screen.top) {
            after.top = screen.top + freeAreaInset(before.top - screen.top, thickness, panelThickness(monitor, 1));
        } else if (shown.bottom == screen.bottom) {
            after.bottom = screen.bottom - freeAreaInset(screen.bottom - before.bottom, thickness, panelThickness(monitor, 2));
        }
    } else {
        const int thickness = std::max<int>(shown.right - shown.left, visibleThickness);
        if (shown.left == screen.left) {
            after.left = screen.left + freeAreaInset(before.left - screen.left, thickness, panelThickness(monitor, 4));
        } else if (shown.right == screen.right) {
            after.right = screen.right - freeAreaInset(screen.right - before.right, thickness, panelThickness(monitor, 8));
        }
    }
    return !EqualRect(&after, &before) && SystemParametersInfoW(SPI_SETWORKAREA, 0, &after, 0);
}
} // namespace

bool TaskbarHider::applyAppBarState(unsigned state)
{
    // Hiding only ever adds auto-hide. If it is off now, the taskbar was already put back (or the user
    // changed the setting since): a state saved earlier is out of date and must not overwrite that.
    if (!primaryExplorerTaskbar()) {
        return false;
    }
    if (!(appBarState() & ABS_AUTOHIDE)) {
        return true;
    }
    setAppBarState(state);
    return (appBarState() & ABS_AUTOHIDE) == (state & ABS_AUTOHIDE);
}

bool TaskbarHider::writeAppBarState(unsigned state)
{
    // A size, a version, flags (bit 0 is auto-hide), then sizes and the place of the taskbar. Only bit 0 is changed.
    constexpr wchar_t kKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StuckRects3";
    constexpr wchar_t kValue[] = L"Settings";
    constexpr size_t kFlags = 8;
    BYTE data[256] = {};
    DWORD size = sizeof(data);
    if (RegGetValueW(HKEY_CURRENT_USER, kKey, kValue, RRF_RT_REG_BINARY, nullptr, data, &size) != ERROR_SUCCESS) {
        return false;
    }
    DWORD ownSize = 0;
    std::memcpy(&ownSize, data, sizeof(ownSize));
    if (size < 2 * kFlags || ownSize != size) {
        return false; // another format than the one known here
    }
    const BYTE flags = static_cast<BYTE>((data[kFlags] & ~ABS_AUTOHIDE) | (state & ABS_AUTOHIDE));
    if (flags == data[kFlags]) {
        return true;
    }
    data[kFlags] = flags;
    return RegSetKeyValueW(HKEY_CURRENT_USER, kKey, kValue, REG_BINARY, data, size) == ERROR_SUCCESS;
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

void TaskbarHider::rememberThickness()
{
    const DPI_AWARENESS_CONTEXT dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    eachExplorerTaskbar([this](HWND h) {
        RECT bar{};
        if (IsWindowVisible(h) && GetWindowRect(h, &bar)) {
            m_thickness[h] = std::min<int>(bar.right - bar.left, bar.bottom - bar.top);
        }
    });
    if (dpi) {
        SetThreadDpiAwarenessContext(dpi);
    }
}

void TaskbarHider::hide()
{
    if (!m_hidden) {
        rememberThickness();
    }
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
    // In real pixels: this program does not scale, and rounded values would not fit.
    const DPI_AWARENESS_CONTEXT dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    eachExplorerTaskbar([this](HWND h) {
        const auto known = m_thickness.find(h);
        if (releaseStrip(h, known == m_thickness.end() ? 0 : known->second)) {
            m_settleTicks = kSettleTicks; // Explorer has moved the windows, even if the free area is now as before
        }
    });
    const std::vector<long> areas = freeAreas();
    if (areas != m_freeAreas) {
        m_freeAreas = areas;
        m_settleTicks = kSettleTicks;
    }
    if (m_settleTicks > 0) {
        --m_settleTicks;
        placeMaximizedWindows();
    }
    if (dpi) {
        SetThreadDpiAwarenessContext(dpi);
    }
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
    m_thickness.clear();
    m_freeAreas.clear();
    m_settleTicks = 0;
}

PlasmaWindows plasmaWindows(unsigned long processId)
{
    struct Search {
        DWORD processId;
        PlasmaWindows found;
    } search{processId, {}};
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        auto &s = *reinterpret_cast<Search *>(lp);
        DWORD owner = 0;
        RECT r{};
        if (IsWindowVisible(h) && GetWindowThreadProcessId(h, &owner) && owner == s.processId && GetWindowRect(h, &r) && !IsRectEmpty(&r)) {
            s.found.any = true;
            s.found.panel = s.found.panel || GetPropW(h, L"KFenetrePanel");
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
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
