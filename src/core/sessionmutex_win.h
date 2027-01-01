// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#pragma once

#include <windows.h>

namespace kfenetre
{

inline constexpr wchar_t kGlobalAccelInstance[] = L"Local\\KFenetreGlobalAccel";
inline constexpr wchar_t kTrayWatcherInstance[] = L"Local\\KFenetreTrayWatcher";
inline constexpr wchar_t kTrayHostInstance[] = L"Local\\KFenetreTrayHost";
inline constexpr wchar_t kWindowManagerInstance[] = L"Local\\KFenetreWindowManager";

inline bool sessionInstanceExists(const wchar_t *name)
{
    const HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, name);
    if (!mutex) {
        return GetLastError() == ERROR_ACCESS_DENIED;
    }
    CloseHandle(mutex);
    return true;
}

/// The caller supplies a distinct Local\ name for each role. Windows closes the handle at process exit.
inline bool claimSessionInstance(const wchar_t *name)
{
    const HANDLE mutex = CreateMutexW(nullptr, FALSE, name);
    if (!mutex) {
        return false;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return false;
    }
    return true;
}

} // namespace kfenetre
