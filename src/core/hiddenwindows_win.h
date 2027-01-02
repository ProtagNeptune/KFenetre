// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <windows.h>

#include <dwmapi.h>
#include <objbase.h>
#include <servprov.h>

#include <initializer_list>

namespace kfenetre
{

/// While a window wobbles, kfenetre-wm shows a bent live picture of it and hides the window itself. Windows keeps it hidden when
/// kfenetre-wm crashes. So every such window has a mark, and whoever notices the crash calls showAll().
struct HiddenWindow {
    /// A property of the window. Also read by the task list of Plasma (patch 0023).
    static constexpr wchar_t kMark[] = L"KFenetreHiddenWindow";

    /// False, and nothing has changed, if it is not possible with this window
    static bool hide(HWND window)
    {
        if (isHidden(window) || isCloaked(window) || IsHungAppWindow(window) || IsHungAppWindow(GetShellWindow())) {
            return false;
        }
        // The way of the virtual desktops: all of it is gone, also the blurred background and the shadow
        SetPropW(window, kMark, reinterpret_cast<HANDLE>(kCloaked)); // the mark first
        if (cloak(window, true)) {
            return true;
        }
        RemovePropW(window, kMark);
        // For a window that Explorer does not know. One with its own device context cannot be see-through, and one that already is
        // has its own values.
        if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) || (GetClassLongPtrW(window, GCL_STYLE) & (CS_OWNDC | CS_CLASSDC))
            || !SetPropW(window, kMark, reinterpret_cast<HANDLE>(kSeeThrough))) {
            return false;
        }
        SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) | WS_EX_LAYERED);
        // 1 of 255: nobody sees it, and the pointer still finds the window
        if (!SetLayeredWindowAttributes(window, 0, 1, LWA_ALPHA)) {
            show(window);
            return false;
        }
        return true;
    }

    static bool isHidden(HWND window)
    {
        return GetPropW(window, kMark) != nullptr;
    }

    /// Back to exactly what it was before. False if it has to be tried again, for example because Explorer is just starting.
    static bool show(HWND window)
    {
        const auto how = reinterpret_cast<INT_PTR>(GetPropW(window, kMark));
        if (how == kCloaked && isCloaked(window) && !cloak(window, false)) {
            return false;
        }
        if (how == kSeeThrough) {
            SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA); // works even if its program does not answer
            if (IsHungAppWindow(window)) {
                return false;
            }
            SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) & ~LONG_PTR(WS_EX_LAYERED));
            RedrawWindow(window, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
        }
        if (how) {
            RemovePropW(window, kMark);
        }
        return true;
    }

    /// Shows all windows that kfenetre-wm has left hidden. False if one of them has to be tried again.
    static bool showAll()
    {
        bool done = true;
        EnumWindows([](HWND window, LPARAM data) -> BOOL {
            if (isHidden(window) && !show(window)) {
                *reinterpret_cast<bool *>(data) = false;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&done));
        return done;
    }

    /// Explorer has to answer for that, and it may hang or be just starting. So a thread of its own goes on until all windows are
    /// back. Waits `patience` milliseconds for it at most.
    static void showAllSoon(DWORD patience = 0)
    {
        bool found = false;
        EnumWindows([](HWND window, LPARAM data) -> BOOL {
            *reinterpret_cast<bool *>(data) = isHidden(window);
            return !isHidden(window);
        }, reinterpret_cast<LPARAM>(&found));
        const HANDLE thread = found ? CreateThread(nullptr, 0, &showUntilDone, nullptr, 0, nullptr) : nullptr;
        if (thread) {
            WaitForSingleObject(thread, patience);
            CloseHandle(thread);
        }
    }

    static DWORD WINAPI showUntilDone(void *)
    {
        for (int i = 0; !showAll(); ++i) {
            Sleep(i < 120 ? 500 : 5000);
        }
        return 0;
    }

private:
    static constexpr INT_PTR kSeeThrough = 1;
    static constexpr INT_PTR kCloaked = 2;

    static bool isCloaked(HWND window)
    {
        DWORD cloaked = 0;
        return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0;
    }

    /// Asks Explorer, which hides the windows of the other virtual desktops like this. Microsoft has not documented these two
    /// interfaces. They get another id when they change, and then Explorer says no and nothing happens.
    static bool cloak(HWND window, bool on)
    {
        constexpr GUID shell{0xC2F03A33, 0x21F5, 0x47FA, {0xB4, 0xBB, 0x15, 0x63, 0x62, 0xA2, 0xF2, 0x39}};
        constexpr GUID views{0x1841C6D7, 0x4F9D, 0x42C0, {0xAF, 0x41, 0x87, 0x47, 0x53, 0x8F, 0x10, 0xE5}};
        constexpr int kGetViewForHwnd = 6;
        constexpr int kSetCloak = 12;
        constexpr int kShellCloak = 1;
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        IServiceProvider *provider = nullptr;
        IUnknown *collection = nullptr;
        IUnknown *view = nullptr;
        bool done = false;
        if (SUCCEEDED(CoCreateInstance(shell, nullptr, CLSCTX_LOCAL_SERVER, __uuidof(IServiceProvider), reinterpret_cast<void **>(&provider)))
            && SUCCEEDED(provider->QueryService(views, views, reinterpret_cast<void **>(&collection)))
            && SUCCEEDED(method<HRESULT(STDMETHODCALLTYPE *)(IUnknown *, HWND, IUnknown **)>(collection, kGetViewForHwnd)(collection, window, &view)) && view) {
            done = SUCCEEDED(method<HRESULT(STDMETHODCALLTYPE *)(IUnknown *, int, int)>(view, kSetCloak)(view, kShellCloak, on ? 2 : 0)) && isCloaked(window) == on;
        }
        for (IUnknown *const object : {view, collection, static_cast<IUnknown *>(provider)}) {
            if (object) {
                object->Release();
            }
        }
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
        return done;
    }

    template<typename Function>
    static Function method(IUnknown *object, int index)
    {
        return reinterpret_cast<Function>((*reinterpret_cast<void ***>(object))[index]);
    }
};

} // namespace kfenetre
