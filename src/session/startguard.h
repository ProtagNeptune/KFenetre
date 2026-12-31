// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <chrono>

namespace kfenetre
{

/// Keeps a broken Plasma from starting at every sign-in. The number of failed starts is kept in a file.
///
/// Every start counts as failed until Plasma has run for a while, so that a PC that froze or lost power counts too.
/// A sign-out during that time is not a failure. Starting KFenetre by hand is always allowed, and a good start resets the count.
class StartGuard
{
public:
    static constexpr unsigned MaxFailures = 3;
    static constexpr std::chrono::seconds GoodAfter{120};

    explicit StartGuard(unsigned failuresBefore)
        : m_before(failuresBefore)
    {
    }

    /// False if a start at sign-in should be skipped.
    bool mayStartAtSignIn() const
    {
        return m_before < MaxFailures;
    }

    /// The number to write before Plasma starts.
    unsigned whileStarting() const
    {
        return m_before < MaxFailures ? m_before + 1 : MaxFailures;
    }

    /// The number to write when Windows or the user ended the session early, without a problem.
    unsigned afterNormalEnd() const
    {
        return m_before;
    }

    static bool isGood(std::chrono::steady_clock::duration running)
    {
        return running >= GoodAfter;
    }

private:
    unsigned m_before;
};

} // namespace kfenetre
