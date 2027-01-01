// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "themepolicy.h"

#include <windows.h>

#include <iterator>
#include <string>

namespace kfenetre
{

/// The mode of kfenetre-session, chosen in the installer or in kfenetre-options:
/// %LOCALAPPDATA%\kfenetre\session.ini, section [Session]
///   Mode=hidden        the Windows taskbar is hidden while Plasma runs (default)
///   Mode=hybrid        the Windows taskbar stays
///   FollowWindowsTheme=1 or 0   Plasma takes light or dark and the accent color from Windows. Without the key: see followsByDefault()
///   WindowManager=1    kfenetre-wm tiles windows and takes the window shortcuts of KDE. Without the key: no
///   WobblyWindows=1    kfenetre-wm lets windows wobble while the user moves them. 2 to 5: more and more. Without the key: no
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

    static FollowTheme followTheme()
    {
        switch (GetPrivateProfileIntW(L"Session", L"FollowWindowsTheme", -1, file().c_str())) {
        case 0: return FollowTheme::Off;
        case 1: return FollowTheme::On;
        default: return FollowTheme::Unset;
        }
    }

    static bool setFollowTheme(bool follow)
    {
        const std::wstring path = file();
        if (path.empty()) {
            return false;
        }
        CreateDirectoryW(path.substr(0, path.find_last_of(L'\\')).c_str(), nullptr);
        return WritePrivateProfileStringW(L"Session", L"FollowWindowsTheme", follow ? L"1" : L"0", path.c_str());
    }

    /// What Plasma does, or will do at its next start if nothing was decided yet.
    static bool followsWindowsTheme()
    {
        const FollowTheme option = followTheme();
        if (option != FollowTheme::Unset) {
            return option == FollowTheme::On;
        }
        // KDE keeps its settings in %LOCALAPPDATA%\kdeglobals
        const std::wstring own = file();
        const std::wstring local = own.substr(0, own.rfind(L"\\kfenetre\\"));
        const auto has = [&local](const wchar_t *name, const wchar_t *key) {
            wchar_t value[8] = {};
            return GetPrivateProfileStringW(L"General", key, L"", value, static_cast<DWORD>(std::size(value)), (local + name).c_str()) > 0;
        };
        wchar_t active[8] = {}; // written by Plasma while it follows, also left there by a removed installation
        GetPrivateProfileStringW(L"General", L"Active", L"", active, static_cast<DWORD>(std::size(active)), (local + L"\\kfenetre\\windows-theme.ini").c_str());
        return followsByDefault(lstrcmpiW(active, L"true") == 0, has(L"\\kdeglobals", L"ColorScheme"), has(L"\\kdeglobals", L"AccentColor"));
    }

    static bool windowManager()
    {
        return GetPrivateProfileIntW(L"Session", L"WindowManager", 0, file().c_str()) == 1;
    }

    static bool setWindowManager(bool on)
    {
        const std::wstring path = file();
        if (path.empty()) {
            return false;
        }
        CreateDirectoryW(path.substr(0, path.find_last_of(L'\\')).c_str(), nullptr);
        return WritePrivateProfileStringW(L"Session", L"WindowManager", on ? L"1" : L"0", path.c_str());
    }

    /// 0: not at all. Otherwise from 1 to 5, the "Wobbliness" of KWin.
    static int wobblyWindows()
    {
        const int level = static_cast<int>(GetPrivateProfileIntW(L"Session", L"WobblyWindows", 0, file().c_str()));
        return level < 0 ? 0 : level > 5 ? 5 : level;
    }

    static bool setWobblyWindows(int level)
    {
        const std::wstring path = file();
        if (path.empty()) {
            return false;
        }
        CreateDirectoryW(path.substr(0, path.find_last_of(L'\\')).c_str(), nullptr);
        return WritePrivateProfileStringW(L"Session", L"WobblyWindows", std::to_wstring(level).c_str(), path.c_str());
    }

    /// Posted to all windows by kfenetre-options after a change of WindowManager or WobblyWindows: kfenetre-session starts
    /// kfenetre-wm, or kfenetre-wm changes or ends.
    static UINT windowManagerMessage()
    {
        return RegisterWindowMessageW(L"KFenetreWindowManagerOption");
    }

    /// Posted to all windows by kfenetre-options after a change of FollowWindowsTheme; plasmashell then reads it again.
    static UINT followThemeMessage()
    {
        return RegisterWindowMessageW(L"KFenetreFollowTheme");
    }
};

} // namespace kfenetre
