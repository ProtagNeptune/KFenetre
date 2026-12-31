// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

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
/// another program is there too, or Windows has already released it.
inline int freeAreaInset(int reserved, int taskbar, int panel)
{
    constexpr int minimum = 4; // a taskbar that hides itself leaves a line of a pixel or two
    if (taskbar < minimum || reserved < taskbar || panel >= reserved) {
        return reserved;
    }
    // Windows puts Plasma's panel at the edge or next to the taskbar.
    const bool onlyTaskbar = reserved - taskbar <= 1 || (panel > 0 && std::abs(reserved - taskbar - panel) <= 1);
    return onlyTaskbar ? panel : reserved;
}

} // namespace kfenetre
