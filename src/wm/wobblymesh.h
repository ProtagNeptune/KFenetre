// SPDX-FileCopyrightText: 2008 Cédric Borgese <cedric.borgese@gmail.com>
// SPDX-License-Identifier: GPL-2.0-or-later
// The movement of KWin's wobbly windows: src/plugins/wobblywindows/wobblywindows.cpp, written for any kind of picture.
#pragma once

#include "geometry.h"

#include <array>

namespace kfenetre::wm
{

/// A window as 4 x 4 weights with springs between them. The one that the user holds follows the window, the others follow it.
class WobblyMesh
{
public:
    struct Point {
        double x = 0;
        double y = 0;
    };
    /// What is seen of a small part of the window: x' = a x + c y + dx, y' = b x + d y + dy, in pixels from its top left corner
    struct Affine {
        double a = 1;
        double b = 0;
        double c = 0;
        double d = 1;
        double dx = 0;
        double dy = 0;
    };

    /// `level` from 1, the default of KWin, to 5, which wobbles most
    explicit WobblyMesh(int level = 1);

    /// At rest, where the window is
    void reset(const Rect &window);
    /// The pointer takes the window here
    void grab(double x, double y, const Rect &window);
    /// It still moves until it is over the window
    void release();
    /// Moves everything by this many milliseconds. Returns false once it is at rest.
    bool advance(double milliseconds, const Rect &window);

    /// Where a point of the window is now. `u` and `v` go from 0 to 1.
    Point at(double u, double v) const;
    /// The part from (u0, v0) to (u1, v1) of a window with this size. Small parts next to each other fit to less than a pixel.
    Affine part(double u0, double v0, double u1, double v1, double width, double height) const;
    bool held() const
    {
        return m_holding;
    }

private:
    static constexpr int kSide = 4;
    static constexpr int kCount = kSide * kSide;
    using Points = std::array<Point, kCount>;

    bool step(const Rect &window);
    static Points grid(const Rect &window);
    static void smooth(Points &points);

    Points m_position{};
    Points m_before{}; ///< one step earlier: what is shown lies between the two, so it also moves evenly at 60 or 165 Hz
    Points m_velocity{};
    double m_time = 0;
    double m_stiffness = 0;
    double m_drag = 0;
    double m_moveFactor = 0;
    int m_held = -1; ///< the weight that the window pulls, also after the user let go
    bool m_holding = false;
    bool m_moving = false;
};

} // namespace kfenetre::wm
