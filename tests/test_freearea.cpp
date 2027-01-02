// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "freearea.h"

using kfenetre::freeAreaInset;
using kfenetre::maximizedSides;
using kfenetre::Sides;

static bool same(const Sides &a, const Sides &b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

int main()
{
    CHECK(freeAreaInset(48, 48, 0) == 0); // taskbar on top, panel elsewhere
    CHECK(freeAreaInset(49, 48, 0) == 0); // rounding with a scale factor
    CHECK(freeAreaInset(48, 48, 40) == 40); // a panel over the strip of the taskbar
    CHECK(freeAreaInset(88, 48, 40) == 40); // a panel next to the strip
    CHECK(freeAreaInset(60, 48, 60) == 60); // a panel thicker than the taskbar
    CHECK(freeAreaInset(0, 48, 0) == 0); // already released
    CHECK(freeAreaInset(40, 48, 40) == 40); // already released, the panel stays
    CHECK(freeAreaInset(78, 48, 0) == 78); // the bar of another program
    CHECK(freeAreaInset(118, 48, 40) == 118); // the same, with a panel
    CHECK(freeAreaInset(2, 2, 0) == 2); // a taskbar that hides itself
    CHECK(freeAreaInset(0, 0, 0) == 0);
    CHECK(freeAreaInset(0, 48, 40) == 40); // Windows lost the strip of the panel
    CHECK(freeAreaInset(2, 2, 40) == 40); // the same, next to a taskbar that hides itself
    CHECK(freeAreaInset(39, 48, 40) == 39); // rounding with a scale factor

    // A panel of 50 pixels at the right, windows with a frame of 9 pixels
    const Sides area{0, 0, 1230, 800};
    const Sides right{-9, -9, 1239, 809};
    CHECK(same(maximizedSides(right, area), right)); // already in its place
    CHECK(same(maximizedSides({-9, -9, 1219, 809}, area), right)); // moved too far
    CHECK(same(maximizedSides({41, -9, 1289, 809}, area), right)); // the panel was at the left before
    CHECK(same(maximizedSides({0, 0, 1170, 800}, area), area)); // a window without a frame
    CHECK(same(maximizedSides({41, -9, 1219, 700}, area), {41, -9, 1219, 700})); // no two sides agree
    return kfResult();
}
