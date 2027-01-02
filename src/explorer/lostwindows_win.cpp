// SPDX-License-Identifier: GPL-2.0-or-later
#include "lostwindows.h"

#ifdef _WIN32

#include <windows.h>

#include <dwmapi.h>

namespace kfenetre::explorer
{
namespace
{
/// Ticks after a change of the screens. Windows moves or minimizes the windows itself meanwhile.
constexpr int kWaitTicks = 6;

Sides sides(const RECT &r)
{
    return {r.left, r.top, r.right, r.bottom};
}

std::vector<Sides> screens()
{
    std::vector<Sides> list;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT rect, LPARAM data) -> BOOL {
        reinterpret_cast<std::vector<Sides> *>(data)->push_back(sides(*rect));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&list));
    return list;
}

/// A window with a title bar that the user can see, also in the taskbar or as a dialog of a program
bool isUserWindow(HWND window)
{
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    DWORD cloaked = 0;
    return (style & WS_VISIBLE) && !(style & WS_MINIMIZE) && (style & WS_CAPTION) == WS_CAPTION && !(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_NOACTIVATE)
        && !(SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) && !IsHungAppWindow(window);
}
} // namespace

int LostWindows::tick()
{
    // In real pixels: this program does not scale
    const DPI_AWARENESS_CONTEXT dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (m_screens.update(screens())) {
        m_waitTicks = kWaitTicks;
    }
    struct Search {
        const RemovedScreens &screens;
        int moved = 0;
    } search{m_screens};
    if (m_waitTicks > 0) {
        --m_waitTicks;
    } else if (m_screens.any()) {
        EnumWindows([](HWND window, LPARAM data) -> BOOL {
            auto &s = *reinterpret_cast<Search *>(data);
            RECT rect{};
            if (!isUserWindow(window) || !GetWindowRect(window, &rect) || !s.screens.isLost(sides(rect))) {
                return TRUE;
            }
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            if (!GetMonitorInfoW(MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST), &info)) {
                return TRUE;
            }
            const Sides place = s.screens.placeIn(sides(info.rcWork), sides(rect));
            if (SetWindowPos(window, nullptr, place.left, place.top, place.right - place.left, place.bottom - place.top,
                             SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS)) {
                ++s.moved;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
    }
    if (dpi) {
        SetThreadDpiAwarenessContext(dpi);
    }
    return search.moved;
}

} // namespace kfenetre::explorer

#endif
