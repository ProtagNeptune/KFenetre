// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "geometry.h"

#include <windows.h>

#include <string>
#include <vector>

namespace kfenetre::wm
{

/// A screen. All values are physical pixels, like everywhere in this program.
struct Screen {
    HMONITOR handle = nullptr;
    std::wstring id; ///< stays the same as long as the monitor is on the same port
    Rect area;
    Rect free; ///< without the taskbar and the panels
    double scale = 1;
};

std::vector<Screen> screens();
/// The screen at a point, or the nearest one. -1 if there is none.
int screenAt(const std::vector<Screen> &screens, double x, double y);

/// A window that the user sees as one, not a panel, a popup, the desktop or a window of another virtual desktop
bool isNormalWindow(HWND window);
bool isResizable(HWND window);
/// Put at a side or a corner by Windows itself
bool isSnapped(HWND window);

/// The window in front if it is a normal one that answers
HWND activeWindow();
/// All normal windows that are not minimized, from the front to the back
std::vector<HWND> visibleWindows();

/// With the invisible borders, as SetWindowPos uses it
Rect outerRect(HWND window);
/// What the user sees
Rect visibleRect(HWND window);

void setOuterRect(HWND window, const Rect &rect);
/// Moves a window so that what the user sees of it fills `rect`. A program can refuse a size that is too small for it.
void setVisibleRect(HWND window, const Rect &rect);
/// Makes a maximized or snapped window a normal one again, without an animation
void makeNormal(HWND window);

/// Brings a window to the front and gives it the keyboard
void activate(HWND window);

} // namespace kfenetre::wm
