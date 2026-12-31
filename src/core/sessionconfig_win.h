// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <windows.h>

#include <iterator>
#include <string>

namespace kfenetre
{

/// The mode of kfenetre-session, chosen in the installer or in kfenetre-options:
/// %LOCALAPPDATA%\kfenetre\session.ini, section [Session]
///   Mode=hidden        the Windows taskbar is hidden while Plasma runs (default)
///   Mode=hybrid        the Windows taskbar stays
struct SessionConfig {
    static std::wstring file()
    {
        wchar_t base[MAX_PATH * 2] = {};
        const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, static_cast<DWORD>(std::size(base)));
        return n > 0 && n < std::size(base) ? std::wstring(base, n) + L"\\kfenetre\\session.ini" : std::wstring();
    }

    static bool hybrid()
    {
        wchar_t mode[16] = {};
        GetPrivateProfileStringW(L"Session", L"Mode", L"hidden", mode, static_cast<DWORD>(std::size(mode)), file().c_str());
        return lstrcmpiW(mode, L"hybrid") == 0;
    }

    static bool setHybrid(bool hybrid)
    {
        const std::wstring path = file();
        if (path.empty()) {
            return false;
        }
        CreateDirectoryW(path.substr(0, path.find_last_of(L'\\')).c_str(), nullptr);
        return WritePrivateProfileStringW(L"Session", L"Mode", hybrid ? L"hybrid" : L"hidden", path.c_str());
    }
};

} // namespace kfenetre
