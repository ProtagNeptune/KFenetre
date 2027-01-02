// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "removedscreens.h"

using kfenetre::RemovedScreens;
using kfenetre::Sides;

int main()
{
    // The main screen and two upright ones to its left
    const Sides main{0, 0, 1920, 1200};
    const Sides near{-1080, 0, 0, 1920};
    const Sides far{-2160, 0, -1080, 1920};
    const Sides onFar{-2000, 300, -1400, 700};
    RemovedScreens screens;
    CHECK(screens.update({main, near, far}));
    CHECK(!screens.update({main, near, far}));
    CHECK(!screens.any());
    CHECK(!screens.isLost(onFar));

    CHECK(screens.update({main, near}));
    CHECK(screens.any());
    CHECK(screens.isLost(onFar));
    CHECK(!screens.isLost({100, 100, 500, 400})); // on a screen that is there
    CHECK(!screens.isLost({-32000, -32000, -31800, -31960})); // never on a screen
    CHECK(!screens.isLost({-1500, 300, -900, 700})); // enough of it is on the near screen
    CHECK(screens.isLost({-1500, 300, -1060, 700})); // twenty pixels are not
    CHECK(screens.isLost({-1500, 1915, -900, 2100})); // nor is a title bar below the lower edge

    CHECK(screens.placeIn({0, 60, 1920, 1200}, onFar) == (Sides{160, 360, 760, 760}));
    CHECK(screens.placeIn({0, 60, 1920, 1200}, {-2160, 1500, -1080, 1900}) == (Sides{0, 800, 1080, 1200}));
    CHECK(screens.placeIn({0, 60, 1920, 1200}, {-2160, 0, -1080, 1920}) == (Sides{0, 60, 1080, 1200}));

    CHECK(!screens.update({})); // asleep
    CHECK(screens.isLost(onFar));
    CHECK(screens.update({main}));
    CHECK(screens.isLost(onFar));
    CHECK(screens.isLost({-900, 100, -300, 500}));
    CHECK(screens.update({main, near, far})); // all are back
    CHECK(!screens.any());

    // Another resolution is not a lost screen for what can still be reached
    CHECK(screens.update({{0, 0, 1280, 800}, near, far}));
    CHECK(screens.any());
    CHECK(!screens.isLost({100, 100, 500, 400}));
    CHECK(screens.isLost({1400, 900, 1900, 1100}));
    return kfResult();
}
