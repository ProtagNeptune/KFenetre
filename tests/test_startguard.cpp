// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "startguard.h"

using kfenetre::StartGuard;

int main()
{
    // Three failed starts, then no more at sign-in
    unsigned failures = 0;
    for (int i = 0; i < 3; ++i) {
        const StartGuard g(failures);
        CHECK(g.mayStartAtSignIn());
        failures = g.whileStarting();
    }
    CHECK(failures == 3);
    CHECK(!StartGuard(failures).mayStartAtSignIn());

    // Started by hand after that: the number does not grow, and an early end does not turn the sign-in start on again
    CHECK(StartGuard(failures).whileStarting() == 3);
    CHECK(StartGuard(failures).afterNormalEnd() == 3);
    CHECK(StartGuard(99).whileStarting() == 3);

    // A sign-out right after the start is not a failure
    CHECK(StartGuard(1).afterNormalEnd() == 1);

    CHECK(!StartGuard::isGood(std::chrono::seconds(119)));
    CHECK(StartGuard::isGood(std::chrono::seconds(120)));
    return kfResult();
}
