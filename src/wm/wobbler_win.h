// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <windows.h>

#include <thread>

namespace kfenetre::wm
{

/// Makes windows wobble while the user moves them, without code in other programs: see LivePicture. Windows still moves the
/// window itself. All of it happens in a thread of its own, so a slow program cannot stop it.
class Wobbler
{
public:
    /// `level` from 1 to 5, see WobblyMesh
    explicit Wobbler(int level);
    ~Wobbler();
    Wobbler(const Wobbler &) = delete;
    Wobbler &operator=(const Wobbler &) = delete;

    /// The user has started to move this window
    void start(HWND window);
    /// The user let go of it
    void release(HWND window);

private:
    void run(int level, HANDLE ready);

    DWORD m_threadId = 0;
    std::thread m_thread;
};

} // namespace kfenetre::wm
