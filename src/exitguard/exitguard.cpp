// SPDX-License-Identifier: GPL-2.0-or-later
//
// When a program ends, Windows first ends all its threads but one, and then lets every library destroy its static objects.
// Some of those of KDE wait for the D-Bus thread of Qt, which is gone by then: they wait forever. The program stays as a dead
// process that nothing can end, keeps its files in use, and keeps System Settings from starting again.
//
// KConfig (patches/upstream/0081) loads this library when the program has finished. Windows calls the libraries in the reverse
// order of loading, so this one is first, and it leaves nothing to the others. Everything is saved at that point: main() has
// returned, and the application object and the static objects of the program itself are destroyed.

#include <windows.h>

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID processEnds)
{
    if (reason == DLL_PROCESS_DETACH && processEnds) {
        DWORD code = 0;
        if (!GetExitCodeProcess(GetCurrentProcess(), &code) || code == STILL_ACTIVE) {
            code = 0;
        }
        TerminateProcess(GetCurrentProcess(), code);
    }
    return TRUE;
}
