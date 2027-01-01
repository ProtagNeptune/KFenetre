// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#ifdef _WIN32

#include <map>
#include <vector>

namespace kfenetre::explorer
{

/// Hides Explorer's taskbars without killing Explorer (Winlogon would respawn it anyway) and puts
/// everything back afterwards. Covers the taskbar of the main screen (Shell_TrayWnd) and those of the
/// other screens (Shell_SecondaryTrayWnd). Never touches the taskbar window owned by kfenetre-tray
/// (title "KFenetreTray").
class TaskbarHider
{
public:
    /// Remembers the current AppBar state, sets auto-hide so the work area is released, hides the windows.
    void hide();
    /// Same, but the user's AppBar state is the one given: a session that ended without restoring left
    /// auto-hide switched on, so the current state is no longer the user's own. If auto-hide is off now,
    /// the given state is out of date and the current one is taken as usual.
    void hide(unsigned userState);
    /// Explorer re-shows its taskbars now and then, and makes a new one when a screen is added: call this
    /// periodically while hidden. Only looks at windows, apart from one AppBar call after Explorer (re)started
    /// and giving back the strip of a taskbar that is not at the bottom.
    void tick();
    /// Undoes hide(): restores the remembered state and shows the taskbar windows. No-op if hide() was not called.
    void restore();
    /// Emergency path (hotkey, crash loop, recovery file): show Explorer's taskbar windows no matter who hid them.
    void forceRestore();
    bool hidden() const
    {
        return m_hidden;
    }
    /// False while hidden() if Explorer had no taskbar yet when hide() was called; tick() fills it in later.
    bool stateKnown() const
    {
        return m_stateKnown;
    }
    /// AppBar state (bit0 auto-hide, bit1 always-on-top) saved by hide(); meaningful once stateKnown() was true.
    unsigned originalState() const
    {
        return m_originalState;
    }
    /// For a separate process (kfenetre-ctl) that only knows the state the session saved on disk.
    /// Does nothing unless auto-hide is on now: hiding only adds auto-hide, so there is nothing else to undo.
    /// Returns true if Explorer now has the auto-hide setting of the given state, or had auto-hide off already.
    static bool applyAppBarState(unsigned state);
    /// For the end of the Windows session, when Explorer is already gone: writes auto-hide to the settings that Explorer
    /// reads when it starts. Explorer must not be running. Returns true if the settings now have the given state.
    static bool writeAppBarState(unsigned state);
    /// Shows every Explorer taskbar window, on all screens. Safe to call at any time.
    static void showAll();
private:
    void applyAutoHide();
    void rememberThickness();

    unsigned m_originalState = 0;
    bool m_hidden = false;
    bool m_stateKnown = false;
    void *m_appliedTo = nullptr; ///< Primary taskbar window (HWND) that last received the auto-hide state.
    int m_pendingTicks = 0;
    std::map<void *, int> m_thickness; ///< Of each taskbar window (HWND) while it was visible, in physical pixels.
    std::vector<long> m_freeAreas; ///< Of all screens at the last tick.
    int m_settleTicks = 0; ///< How many ticks maximized windows are still put in their place.
};

/// The windows that Plasma shows now
struct PlasmaWindows {
    bool panel = false; ///< a panel that keeps its own space
    bool any = false;
};
PlasmaWindows plasmaWindows(unsigned long processId);

bool explorerRunning();
/// Starts explorer.exe if no Explorer process owns a taskbar window. Returns true if one is (now) present.
bool ensureExplorerRunning();

} // namespace kfenetre::explorer

#endif
