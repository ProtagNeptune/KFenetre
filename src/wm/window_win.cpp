// SPDX-License-Identifier: GPL-2.0-or-later
#include "window_win.h"

#include "hiddenwindows_win.h"

#include <dwmapi.h>

#include <algorithm>
#include <iterator>

namespace kfenetre::wm
{

namespace
{
Rect fromRect(const RECT &r)
{
    return {double(r.left), double(r.top), double(r.right), double(r.bottom)};
}

bool isCloaked(HWND window)
{
    DWORD cloaked = 0;
    return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0 && !HiddenWindow::isHidden(window);
}

bool isShellWindow(HWND window)
{
    wchar_t name[64] = {};
    GetClassNameW(window, name, int(std::size(name)));
    for (const wchar_t *shell : {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"XamlExplorerHostIslandWindow", L"ForegroundStaging"}) {
        if (lstrcmpW(name, shell) == 0) {
            return true;
        }
    }
    return false;
}

bool same(const Rect &a, const Rect &b)
{
    return std::abs(a.left - b.left) < 1 && std::abs(a.top - b.top) < 1 && std::abs(a.right - b.right) < 1 && std::abs(a.bottom - b.bottom) < 1;
}
} // namespace

std::vector<Screen> screens()
{
    std::vector<Screen> result;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info)) {
            return TRUE;
        }
        Screen screen;
        screen.handle = monitor;
        screen.area = fromRect(info.rcMonitor);
        screen.free = fromRect(info.rcWork);
        DISPLAY_DEVICEW device{};
        device.cb = sizeof(device);
        const bool named = EnumDisplayDevicesW(info.szDevice, 0, &device, EDD_GET_DEVICE_INTERFACE_NAME) && device.DeviceID[0];
        screen.id = named ? device.DeviceID : info.szDevice;
        reinterpret_cast<std::vector<Screen> *>(data)->push_back(std::move(screen));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&result));
    for (Screen &screen : result) {
        // The scale of the screen, asked through the official function of shcore.dll
        static const auto dpiForMonitor = reinterpret_cast<HRESULT(WINAPI *)(HMONITOR, int, UINT *, UINT *)>(
            reinterpret_cast<void *>(GetProcAddress(LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), "GetDpiForMonitor")));
        UINT x = 96;
        UINT y = 96;
        if (dpiForMonitor && SUCCEEDED(dpiForMonitor(screen.handle, 0, &x, &y))) {
            screen.scale = x / 96.0;
        }
    }
    return result;
}

int screenAt(const std::vector<Screen> &screens, double x, double y)
{
    const HMONITOR monitor = MonitorFromPoint({LONG(x), LONG(y)}, MONITOR_DEFAULTTONEAREST);
    for (std::size_t i = 0; i < screens.size(); ++i) {
        if (screens[i].handle == monitor) {
            return int(i);
        }
    }
    return screens.empty() ? -1 : 0;
}

bool isNormalWindow(HWND window)
{
    if (!window || !IsWindowVisible(window) || GetAncestor(window, GA_ROOT) != window || isCloaked(window) || isShellWindow(window)) {
        return false;
    }
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    const LONG_PTR extended = GetWindowLongPtrW(window, GWL_EXSTYLE);
    // Panels and the desktop of Plasma have no title bar and no border, and neither do full-screen programs
    return !(extended & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) && ((style & WS_CAPTION) == WS_CAPTION || (style & WS_THICKFRAME));
}

bool isResizable(HWND window)
{
    return isNormalWindow(window) && (GetWindowLongPtrW(window, GWL_STYLE) & WS_THICKFRAME);
}

bool isSnapped(HWND window)
{
    static const auto arranged = reinterpret_cast<BOOL(WINAPI *)(HWND)>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowArranged")));
    return arranged && arranged(window);
}

HWND activeWindow()
{
    HWND window = GetForegroundWindow();
    window = window ? GetAncestor(window, GA_ROOT) : nullptr;
    return isNormalWindow(window) && !IsIconic(window) && !IsHungAppWindow(window) ? window : nullptr;
}

std::vector<HWND> visibleWindows()
{
    std::vector<HWND> result;
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        if (isNormalWindow(window) && !IsIconic(window)) {
            reinterpret_cast<std::vector<HWND> *>(data)->push_back(window);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&result));
    return result;
}

Rect outerRect(HWND window)
{
    RECT r{};
    GetWindowRect(window, &r);
    return fromRect(r);
}

Rect visibleRect(HWND window)
{
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)))) {
        GetWindowRect(window, &r);
    }
    return fromRect(r);
}

void setOuterRect(HWND window, const Rect &rect)
{
    SetWindowPos(window, nullptr, int(rect.left), int(rect.top), int(rect.width()), int(rect.height()), SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
}

void setVisibleRect(HWND window, const Rect &rect)
{
    // The second time is for a screen with another scale: the program changes the size of its window when it gets there, and
    // the borders are wider or narrower.
    for (int i = 0; i < 2 && !IsHungAppWindow(window); ++i) {
        const Rect outer = outerRect(window);
        const Rect visible = visibleRect(window);
        if (same(visible, rect)) {
            return;
        }
        setOuterRect(window, {rect.left - (visible.left - outer.left), rect.top - (visible.top - outer.top), rect.right + (outer.right - visible.right),
                              rect.bottom + (outer.bottom - visible.bottom)});
    }
}

void makeNormal(HWND window)
{
    WINDOWPLACEMENT placement{};
    placement.length = sizeof(placement);
    if (!GetWindowPlacement(window, &placement)) {
        return;
    }
    const BOOL off = TRUE;
    const BOOL on = FALSE;
    DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &off, sizeof(off)); // no animation: it moves again at once
    placement.showCmd = SW_SHOWNORMAL;
    placement.flags = 0;
    SetWindowPlacement(window, &placement);
    DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &on, sizeof(on));
}

void activate(HWND window)
{
    // Windows only lets the program that got the last input change the window in front. This empty input counts.
    INPUT input{};
    input.type = INPUT_MOUSE;
    SendInput(1, &input, sizeof(input));
    SetForegroundWindow(window);
}

} // namespace kfenetre::wm
