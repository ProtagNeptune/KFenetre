// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <cstdlib>

namespace kfenetre
{

/// The free area for maximized windows, at one edge of a screen, while the Windows taskbar at that edge is hidden.
/// Windows keeps the strip of the taskbar out of the free area unless the taskbar is at the bottom, where it can
/// hide itself. All values are distances from the edge of the screen in pixels.
///   reserved  what Windows keeps free now
///   taskbar   thickness of the hidden taskbar
///   panel     thickness of Plasma's own panel at this edge, 0 = none
/// Returns the distance that should be kept free. It is `reserved` when the strip is not the taskbar's: the bar of
/// another program is there too, or Windows has already released it. It is never less than the panel needs.
inline int freeAreaInset(int reserved, int taskbar, int panel)
{
    if (reserved < panel - 1) {
        return panel; // Windows forgets the strip of the panel at times when a screen comes or goes
    }
    constexpr int minimum = 4; // a taskbar that hides itself leaves a line of a pixel or two
    if (taskbar < minimum || reserved < taskbar || panel >= reserved) {
        return reserved;
    }
    // Windows puts Plasma's panel at the edge or next to the taskbar.
    const bool onlyTaskbar = reserved - taskbar <= 1 || (panel > 0 && std::abs(reserved - taskbar - panel) <= 1);
    return onlyTaskbar ? panel : reserved;
}

/// The sides of a screen area or of a window, in pixels
struct Sides {
    long left;
    long top;
    long right;
    long bottom;
};

/// Where a maximized window belongs in the free area `area`. Its frame lies outside of it by the same few pixels on
/// every side, so two sides that agree show how many. Returns `window` itself when that cannot be told.
inline Sides maximizedSides(const Sides &window, const Sides &area)
{
    constexpr long widestFrame = 32;
    const long outside[] = {area.left - window.left, area.top - window.top, window.right - area.right, window.bottom - area.bottom};
    for (int i = 0; i < 4; ++i) {
        if (outside[i] < 0 || outside[i] > widestFrame) {
            continue;
        }
        if (std::count(outside + i + 1, outside + 4, outside[i]) > 0) {
            const long frame = outside[i];
            return {area.left - frame, area.top - frame, area.right + frame, area.bottom + frame};
        }
    }
    return window;
}

} // namespace kfenetre
