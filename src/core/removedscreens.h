// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "freearea.h"

#include <algorithm>
#include <vector>

namespace kfenetre
{

inline bool operator==(const Sides &a, const Sides &b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

/// The screens that were unplugged since Plasma started. Windows minimizes or moves what was on them, but a window that is
/// restored later can come back at its old place, where nobody can reach it.
class RemovedScreens
{
public:
    /// Takes the screens that are there now. Returns true if they have changed.
    bool update(const std::vector<Sides> &screens)
    {
        if (screens.empty() || screens == m_screens) {
            return false; // none at all: the PC is going to sleep
        }
        for (const Sides &old : m_screens) {
            if (!contains(m_removed, old)) {
                m_removed.push_back(old);
            }
        }
        m_screens = screens;
        m_removed.erase(std::remove_if(m_removed.begin(), m_removed.end(), [this](const Sides &s) {
            return contains(m_screens, s);
        }), m_removed.end());
        return true;
    }

    bool any() const
    {
        return !m_removed.empty();
    }

    /// True if `window` is on a screen that is gone, and no other one shows enough of its title bar to drag it back. A window
    /// that was never on a screen is none of our business: some programs keep one outside on purpose.
    bool isLost(const Sides &window) const
    {
        return screenOf(window) && std::none_of(m_screens.begin(), m_screens.end(), [&window](const Sides &screen) {
            constexpr long titleBar = 32;
            const long wide = (std::min)(window.right, screen.right) - (std::max)(window.left, screen.left);
            const long high = (std::min)((std::min)(window.top + titleBar, window.bottom), screen.bottom) - (std::max)(window.top, screen.top);
            return high >= titleBar / 4 && wide >= (std::min)(2 * titleBar, window.right - window.left);
        });
    }

    /// The same place in the free area `area` of another screen, and smaller if it does not fit
    Sides placeIn(const Sides &area, const Sides &window) const
    {
        const Sides *const old = screenOf(window);
        const long width = (std::min)(window.right - window.left, area.right - area.left);
        const long height = (std::min)(window.bottom - window.top, area.bottom - area.top);
        const long left = std::clamp(area.left + (old ? window.left - old->left : 0), area.left, area.right - width);
        const long top = std::clamp(area.top + (old ? window.top - old->top : 0), area.top, area.bottom - height);
        return {left, top, left + width, top + height};
    }

private:
    static bool contains(const std::vector<Sides> &list, const Sides &screen)
    {
        return std::find(list.begin(), list.end(), screen) != list.end();
    }

    const Sides *screenOf(const Sides &window) const
    {
        const auto it = std::find_if(m_removed.begin(), m_removed.end(), [&window](const Sides &s) {
            return window.left < s.right && window.right > s.left && window.top < s.bottom && window.bottom > s.top;
        });
        return it == m_removed.end() ? nullptr : &*it;
    }

    std::vector<Sides> m_screens;
    std::vector<Sides> m_removed;
};

} // namespace kfenetre
