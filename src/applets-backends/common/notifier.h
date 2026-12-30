/*
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <functional>
#include <mutex>
#include <utility>

/*
 * Passes a "something changed" callback from a Windows thread to a worker. After detach() returns, the callback is
 * never called again, even if Windows still delivers a late notification.
 */
class Notifier
{
public:
    explicit Notifier(std::function<void()> callback)
        : m_callback(std::move(callback))
    {
    }

    void notify()
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (m_callback) {
            m_callback();
        }
    }

    void detach()
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_callback = nullptr;
    }

private:
    std::mutex m_mutex;
    std::function<void()> m_callback;
};
