// SPDX-License-Identifier: GPL-2.0-or-later
// The rules for the neighbours of a window follow KWin (src/useractions.cpp, src/placement.cpp, src/workspace.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace kfenetre::wm
{

struct Rect {
    double left = 0;
    double top = 0;
    double right = 0;
    double bottom = 0;

    double width() const
    {
        return right - left;
    }
    double height() const
    {
        return bottom - top;
    }
    double centerX() const
    {
        return (left + right) / 2;
    }
    double centerY() const
    {
        return (top + bottom) / 2;
    }
    bool contains(double x, double y) const
    {
        return x >= left && x < right && y >= top && y < bottom;
    }
    Rect movedTo(double x, double y) const
    {
        return {x, y, x + width(), y + height()};
    }
};

inline bool operator==(const Rect &a, const Rect &b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

enum class Edge {
    Left,
    Top,
    Right,
    Bottom,
};

/// The window to switch to from a window at `from`, in the direction of `edge`, or -1. Near ones come first, and those that are
/// not straight ahead count as further away. Without one in that direction, the search starts again at the other end of `desktop`.
inline int windowInDirection(const std::vector<Rect> &windows, const Rect &from, Edge edge, const Rect &desktop)
{
    const auto best = [&](double x, double y) {
        int found = -1;
        double bestScore = 0;
        for (std::size_t i = 0; i < windows.size(); ++i) {
            const double dx = windows[i].centerX() - x;
            const double dy = windows[i].centerY() - y;
            const bool sideways = edge == Edge::Left || edge == Edge::Right;
            const double distance = edge == Edge::Left ? -dx : edge == Edge::Right ? dx : edge == Edge::Top ? -dy : dy;
            const double offset = std::abs(sideways ? dy : dx);
            if (distance <= 0) {
                continue;
            }
            const double score = distance + offset + offset * offset / distance;
            if (found < 0 || score < bestScore) {
                found = int(i);
                bestScore = score;
            }
        }
        return found;
    };
    const double x = from.centerX();
    const double y = from.centerY();
    const int found = best(x, y);
    if (found >= 0) {
        return found;
    }
    switch (edge) {
    case Edge::Left: return best(desktop.right, y);
    case Edge::Right: return best(desktop.left, y);
    case Edge::Top: return best(x, desktop.bottom);
    case Edge::Bottom: return best(x, desktop.top);
    }
    return -1;
}

/// Where the side `position` of a window stops when it moves towards `edge`: at the next window in the way, or at the end of the
/// free area `area`. `window` is the whole window: only those that are beside it count. `outer`: the side that moves is the
/// front one and stops at the near side of the other windows. Otherwise it is the back one and stops at their far side.
inline double stopInDirection(const std::vector<Rect> &others, const Rect &window, double position, Edge edge, const Rect &area, bool outer)
{
    const bool sideways = edge == Edge::Left || edge == Edge::Right;
    const bool back = edge == Edge::Left || edge == Edge::Top; // towards smaller numbers
    double stop = edge == Edge::Left ? area.left : edge == Edge::Top ? area.top : edge == Edge::Right ? area.right : area.bottom;
    if (back ? position <= stop : position >= stop) {
        return position;
    }
    for (const Rect &other : others) {
        const bool beside = sideways ? window.top < other.bottom && other.top < window.bottom : window.left < other.right && other.left < window.right;
        if (!beside) {
            continue;
        }
        const double first = sideways ? other.left : other.top;
        const double last = sideways ? other.right : other.bottom;
        const double side = back == outer ? last : first;
        if (back ? side > stop && side < position : side < stop && side > position) {
            stop = side;
        }
    }
    return stop;
}

/// The screen next to `current` in the direction of `edge`, or `current` itself. Only screens at the same height count for left
/// and right, and only those above or below for up and down.
inline int screenInDirection(const std::vector<Rect> &screens, int current, Edge edge)
{
    const Rect &from = screens[std::size_t(current)];
    const bool sideways = edge == Edge::Left || edge == Edge::Right;
    const bool back = edge == Edge::Left || edge == Edge::Top;
    int found = current;
    double nearest = 0;
    for (std::size_t i = 0; i < screens.size(); ++i) {
        const Rect &s = screens[i];
        const bool inLine = sideways ? s.top < from.bottom && s.bottom > from.top : s.left < from.right && s.right > from.left;
        const double distance = (sideways ? s.centerX() - from.centerX() : s.centerY() - from.centerY()) * (back ? -1 : 1);
        if (int(i) != current && inLine && distance > 0 && (found == current || distance < nearest)) {
            found = int(i);
            nearest = distance;
        }
    }
    return found;
}

/// The next or the previous screen, from the top left to the bottom right, and then again from the start.
inline int nextScreen(const std::vector<Rect> &screens, int current, bool forward)
{
    std::vector<int> order;
    for (std::size_t i = 0; i < screens.size(); ++i) {
        order.push_back(int(i));
    }
    std::sort(order.begin(), order.end(), [&screens](int a, int b) {
        const Rect &r = screens[std::size_t(a)];
        const Rect &s = screens[std::size_t(b)];
        return r.left != s.left ? r.left < s.left : r.top < s.top;
    });
    const std::size_t at = std::size_t(std::find(order.begin(), order.end(), current) - order.begin());
    return order[(at + (forward ? 1 : order.size() - 1)) % order.size()];
}

} // namespace kfenetre::wm
