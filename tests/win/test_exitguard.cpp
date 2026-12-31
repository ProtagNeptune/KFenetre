// SPDX-License-Identifier: GPL-2.0-or-later
// kfenetre-exit.dll ends a program before its other libraries are called, and keeps its exit code.
#include <corecrt_startup.h>
#include <windows.h>

#include <cstdio>
#include <string>

extern "C" __declspec(dllimport) int slowLibrary();

namespace
{
std::wstring s_guard;

void loadGuard()
{
    if (!LoadLibraryW(s_guard.c_str())) {
        std::printf("kfenetre-exit.dll was not loaded: %lu\n", GetLastError());
    }
}

/// The exit code of this program started with the arguments, or STILL_ACTIVE after the time
DWORD run(const std::wstring &arguments, DWORD milliseconds)
{
    wchar_t self[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(self) + L"\" " + arguments;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(self, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        return 1000;
    }
    DWORD code = STILL_ACTIVE;
    if (WaitForSingleObject(process.hProcess, milliseconds) == WAIT_OBJECT_0) {
        GetExitCodeProcess(process.hProcess, &code);
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code;
}
}

int wmain(int argc, wchar_t **argv)
{
    if (argc == 3 && std::wstring(argv[1]) == L"child") {
        s_guard = argv[2];
        if (s_guard != L"none") {
            _crt_atexit(loadGuard);
        }
        return slowLibrary();
    }
    if (argc != 2) {
        std::printf("usage: test_exitguard <kfenetre-exit.dll>\n");
        return 1;
    }
    const DWORD without = run(L"child none", 2000);
    const DWORD with = run(L"child \"" + std::wstring(argv[1]) + L"\"", 10000);
    std::printf("without: %lu, with: %lu\n", without, with);
    return without == STILL_ACTIVE && with == 7 ? 0 : 1;
}
