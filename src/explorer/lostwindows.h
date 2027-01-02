// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "removedscreens.h"

namespace kfenetre::explorer
{

/// Brings back windows that are at a place where a screen was before it was unplugged.
class LostWindows
{
public:
    /// Call it twice a second. Returns how many windows it has moved.
    int tick();

private:
    RemovedScreens m_screens;
    int m_waitTicks = 0;
};

} // namespace kfenetre::explorer
