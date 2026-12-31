// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "launchpolicy.h"

using namespace kfenetre;
using namespace std::chrono_literals;

int main()
{
    CHECK(canStartSession(SessionToken::Default));
    CHECK(canStartSession(SessionToken::Limited));
    CHECK(!canStartSession(SessionToken::Full));
    CHECK(!canStartSession(SessionToken::Unknown));

    using Clock = HelperRetry::Clock;
    const Clock::time_point start{};
    HelperRetry globalAccel(start);
    HelperRetry trayWatcher(start);
    HelperRetry trayHost(start + 2s);
    CHECK(globalAccel.mayStart(start, false, false));
    CHECK(!globalAccel.mayStart(start, true, false));
    CHECK(!globalAccel.mayStart(start, false, true));
    CHECK(trayWatcher.mayStart(start, false, false));
    CHECK(!trayHost.mayStart(start, false, false));
    CHECK(trayHost.mayStart(start + 2s, false, false));

    globalAccel.recordStart(start);
    CHECK(!globalAccel.mayStart(start + 1999ms, false, false));
    CHECK(globalAccel.mayStart(start + 2s, false, false));
    globalAccel.recordStart(start + 2s);
    CHECK(!globalAccel.mayStart(start + 4s, false, true));
    CHECK(globalAccel.mayStart(start + 4s, false, false)); // shutdown cancelled
    globalAccel.recordStart(start + 4s);
    CHECK(!globalAccel.mayStart(start + 6s, true, false));
    CHECK(globalAccel.mayStart(start + 6s, false, false));
    globalAccel.recordStart(start + 6s);
    CHECK(!globalAccel.mayStart(start + 1h, false, false));
    CHECK(trayWatcher.mayStart(start + 1h, false, false));
    return kfResult();
}
