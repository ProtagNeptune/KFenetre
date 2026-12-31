// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <chrono>

namespace kfenetre
{

enum class SessionToken {
    Unknown,
    Default, ///< No linked token. Includes administrators with Admin Approval Mode off.
    Full, ///< Elevated half of a split token.
    Limited, ///< Unelevated half of a split token.
};

constexpr bool canStartSession(SessionToken token)
{
    return token == SessionToken::Default || token == SessionToken::Limited;
}

/// The initial start and up to three retries per helper for each run of Plasma.
class HelperRetry
{
public:
    using Clock = std::chrono::steady_clock;

    explicit HelperRetry(Clock::time_point firstStart)
        : m_nextStart(firstStart)
    {
    }

    bool mayStart(Clock::time_point now, bool running, bool sessionEnding) const
    {
        return !running && !sessionEnding && m_attempts < 4 && now >= m_nextStart;
    }

    /// Count a failed launch as well as a process that started and later exited.
    void recordStart(Clock::time_point now)
    {
        ++m_attempts;
        m_nextStart = now + std::chrono::seconds(2);
    }

private:
    Clock::time_point m_nextStart;
    unsigned m_attempts = 0;
};

} // namespace kfenetre
