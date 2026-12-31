// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <chrono>
#include <optional>

namespace kfenetre
{

/// Hidden Mode: tells when the Windows taskbar can go. It stays until Plasma has a panel, so that a slow start never
/// leaves the user without any taskbar. The first start of a new version can take a minute on a slow PC.
class PanelWait
{
public:
    using TimePoint = std::chrono::steady_clock::time_point;
    /// Plasma without a panel that keeps its own space (none at all, or one that hides itself): how long after its first window
    static constexpr std::chrono::seconds WithoutPanel{20};

    /// `panel`: Plasma has a visible panel that keeps its own space. `window`: Plasma has a visible window.
    bool ready(TimePoint now, bool panel, bool window)
    {
        if (panel) {
            return true;
        }
        if (!window) {
            m_since.reset();
            return false;
        }
        if (!m_since) {
            m_since = now;
        }
        return now - *m_since >= WithoutPanel;
    }

private:
    std::optional<TimePoint> m_since;
};

} // namespace kfenetre
