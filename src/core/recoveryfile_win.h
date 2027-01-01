// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <windows.h>

#include <string>

namespace kfenetre
{

/// %LOCALAPPDATA%\kfenetre\restore-explorer.txt: when it appears, kfenetre-session ends Plasma and gives Explorer back.
/// People make it by hand, and Explorer hides the ends of file names by default. So every file whose name starts like this
/// counts: restore-explorer, restore-explorer.txt.txt, and restore-explorer.flag, the name in the first release.
struct RecoveryFile {
    static std::wstring path(const std::wstring &directory)
    {
        return directory + L"\\restore-explorer.txt";
    }

    static bool exists(const std::wstring &directory)
    {
        bool found = false;
        each(directory, [&found](const std::wstring &) {
            found = true;
        });
        return found;
    }

    static void remove(const std::wstring &directory)
    {
        each(directory, [](const std::wstring &file) {
            DeleteFileW(file.c_str());
        });
    }

private:
    template<typename Action>
    static void each(const std::wstring &directory, Action action)
    {
        WIN32_FIND_DATAW data{};
        const HANDLE search = FindFirstFileW((directory + L"\\restore-explorer*").c_str(), &data);
        if (search == INVALID_HANDLE_VALUE) {
            return;
        }
        do {
            if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                action(directory + L"\\" + data.cFileName);
            }
        } while (FindNextFileW(search, &data));
        FindClose(search);
    }
};

} // namespace kfenetre
