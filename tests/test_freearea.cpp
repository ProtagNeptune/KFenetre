// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "freearea.h"

using kfenetre::freeAreaInset;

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
    return kfResult();
}
