// SPDX-License-Identifier: GPL-2.0-or-later
// Based on KWin: src/tiles/quicktile.cpp, and handleQuickTileShortcut() in src/window.cpp
// SPDX-FileCopyrightText: 2022 Marco Martin <mart@kde.org>
#pragma once

#include "geometry.h"

namespace kfenetre::wm
{

/// The sides of the screen that a window is tiled to. Two of them are a corner.
enum QuickTile : unsigned {
    QuickNone = 0,
    QuickLeft = 1,
    QuickRight = 2,
    QuickTop = 4,
    QuickBottom = 8,
};

/// What a window that is tiled to `current` becomes when the user asks for `wanted`: Left and then Top is the top left corner,
/// and Right from there is the top half.
inline unsigned combinedQuickTile(unsigned wanted, unsigned current)
{
    const bool corner = (wanted & (QuickLeft | QuickRight)) && (wanted & (QuickTop | QuickBottom));
    if (corner) {
        return wanted;
    }
    const auto opposite = [](unsigned side) -> unsigned {
        switch (side) {
        case QuickLeft: return QuickRight;
        case QuickRight: return QuickLeft;
        case QuickTop: return QuickBottom;
        default: return QuickTop;
        }
    };
    const bool noSide = !(current & (QuickLeft | QuickRight));
    const bool noHeight = !(current & (QuickTop | QuickBottom));
    if (noSide != noHeight) { // one half of the screen
        return (current & ~opposite(wanted)) | wanted;
    }
    // A corner gives up the other side first. Without a tile there is nothing to give up.
    return current & opposite(wanted) ? current & ~opposite(wanted) : current | wanted;
}

/// The halves and quarters of one screen. All of them meet at the same point, which moves when a window in them is resized.
class QuickTiles
{
public:
    static constexpr double kSmallest = 0.15; ///< Part of the screen that stays on each side

    /// In parts of the free area, from 0 to 1
    Rect geometry(unsigned tile) const
    {
        Rect r{0, 0, 1, 1};
        if (tile & QuickLeft) {
            r.right = m_x;
        } else if (tile & QuickRight) {
            r.left = m_x;
        }
        if (tile & QuickTop) {
            r.bottom = m_y;
        } else if (tile & QuickBottom) {
            r.top = m_y;
        }
        return r;
    }

    /// The user gave the window in `tile` this size. False if the window left its tile, because another side was moved.
    bool resize(unsigned tile, const Rect &wanted)
    {
        constexpr double same = 0.004;
        const Rect now = geometry(tile);
        const auto moved = [](double a, double b) {
            return std::abs(a - b) > same;
        };
        const bool left = moved(now.left, wanted.left);
        const bool top = moved(now.top, wanted.top);
        const bool right = moved(now.right, wanted.right);
        const bool bottom = moved(now.bottom, wanted.bottom);
        if ((left && !(tile & QuickRight)) || (right && !(tile & QuickLeft)) || (top && !(tile & QuickBottom)) || (bottom && !(tile & QuickTop))) {
            return false;
        }
        if (left || right) {
            m_x = std::clamp(left ? wanted.left : wanted.right, kSmallest, 1 - kSmallest);
        }
        if (top || bottom) {
            m_y = std::clamp(top ? wanted.top : wanted.bottom, kSmallest, 1 - kSmallest);
        }
        return true;
    }

    /// `used`: all tiles that have a window. The halves are equal again once nothing depends on their size.
    void resetUnused(const std::vector<unsigned> &used)
    {
        const auto any = [&used](unsigned sides) {
            return std::any_of(used.begin(), used.end(), [sides](unsigned tile) {
                return (tile & sides) != 0;
            });
        };
        if (!any(QuickLeft | QuickRight)) {
            m_x = 0.5;
        }
        if (!any(QuickTop | QuickBottom)) {
            m_y = 0.5;
        }
    }

private:
    double m_x = 0.5;
    double m_y = 0.5;
};

} // namespace kfenetre::wm
