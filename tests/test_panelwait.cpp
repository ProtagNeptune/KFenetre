// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "panelwait.h"

using kfenetre::PanelWait;
using std::chrono::seconds;

int main()
{
    const PanelWait::TimePoint start{};

    // A panel: at once
    CHECK(PanelWait().ready(start, true, true));

    // Plasma shows nothing yet: the taskbar stays, however long it takes
    PanelWait slow;
    CHECK(!slow.ready(start, false, false));
    CHECK(!slow.ready(start + seconds(600), false, false));
    CHECK(slow.ready(start + seconds(601), true, true));

    // A desktop without a panel
    PanelWait none;
    CHECK(!none.ready(start + seconds(5), false, true));
    CHECK(!none.ready(start + seconds(24), false, true));
    CHECK(none.ready(start + seconds(25), false, true));

    // Plasma crashed and started again: the time starts again too
    PanelWait again;
    CHECK(!again.ready(start, false, true));
    CHECK(!again.ready(start + seconds(10), false, false));
    CHECK(!again.ready(start + seconds(21), false, true));
    CHECK(again.ready(start + seconds(41), false, true));
    return kfResult();
}
