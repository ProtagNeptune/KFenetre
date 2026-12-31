// SPDX-License-Identifier: GPL-2.0-or-later
// A library that needs 15 seconds when the program ends, like a KDE library that waits for a thread
#include <windows.h>

extern "C" __declspec(dllexport) int slowLibrary()
{
    return 7;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID processEnds)
{
    if (reason == DLL_PROCESS_DETACH && processEnds) {
        Sleep(15000);
    }
    return TRUE;
}
