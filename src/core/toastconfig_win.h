// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "toastrules.h"

#include <windows.h>

#include <iterator>
#include <string>
#include <vector>

namespace kfenetre
{

/// The setting of kfenetre-toastmirror, written by "kfenetre-ctl notifications":
/// %LOCALAPPDATA%\kfenetre\kfenetre.ini, section [ToastMirror]
///   Enabled=1          show the notifications of Windows programs in Plasma (default 0)
///   Exclude=Mail|...   programs left out: the name Windows shows or the AppUserModelID, separated by |
struct ToastConfig {
    bool enabled = false;
    std::vector<std::wstring> excluded;

    static std::wstring file()
    {
        wchar_t base[MAX_PATH * 2] = {};
        const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, static_cast<DWORD>(std::size(base)));
        return n > 0 && n < std::size(base) ? std::wstring(base, n) + L"\\kfenetre\\kfenetre.ini" : std::wstring();
    }

    static ToastConfig read()
    {
        ToastConfig c;
        const std::wstring path = file();
        if (path.empty()) {
            return c;
        }
        c.enabled = GetPrivateProfileIntW(L"ToastMirror", L"Enabled", 0, path.c_str()) == 1;
        std::wstring value(32767, L'\0');
        value.resize(GetPrivateProfileStringW(L"ToastMirror", L"Exclude", L"", value.data(), static_cast<DWORD>(value.size()), path.c_str()));
        c.excluded = splitPrograms(value);
        return c;
    }

    bool write() const
    {
        const std::wstring path = file();
        if (path.empty()) {
            return false;
        }
        CreateDirectoryW(path.substr(0, path.find_last_of(L'\\')).c_str(), nullptr);
        // Windows keeps names in any language only if the file starts out as UTF-16
        const HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            const wchar_t bom = 0xFEFF;
            DWORD written = 0;
            WriteFile(h, &bom, sizeof(bom), &written, nullptr);
            CloseHandle(h);
        }
        const std::wstring list = joinPrograms(excluded);
        return WritePrivateProfileStringW(L"ToastMirror", L"Exclude", list.c_str(), path.c_str())
            && WritePrivateProfileStringW(L"ToastMirror", L"Enabled", enabled ? L"1" : L"0", path.c_str());
    }
};

/// Exit codes of "kfenetre-toastmirror --status"
enum ToastStatus : unsigned long {
    ToastAccessUndecided = 10,
    ToastAccessDenied = 11,
    ToastAccessError = 12,
    ToastAccessAllowed = 1000, ///< plus the number of notifications Windows returns
};

} // namespace kfenetre
