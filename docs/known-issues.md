# Known issues

State as of 1 January 2027.

## Seen in the test of 30 December (virtual machine)

| Problem | State |
| --- | --- |
| In Hybrid Mode, Plasma's panel covers Explorer's taskbar and both show through | fixed (patches 0032 and 0086): the panel is at the opposite edge |
| System Settings had one page and no icons | fixed (patches 0018, 0021) |
| Few widgets; "show desktop", spacer and pager failed to load | fixed (0017, 0024, 0026, tray widgets) |
| No blur, so text behind the launcher showed through | fixed (0019, 0020) |
| Window previews were empty | fixed (0020, 0022) |
| A Store app opened behind other windows and had no panel icon | fixed (0023) |
| A tray popup opened at the top left, partly off screen | fixed (tray host) |
| The recovery hotkey also closed apps started from Plasma | fixed: they stay open |
| Some launcher text in English on French Windows | partly addressed; not tested |
| Clicking the panel button of a minimized window sometimes did nothing | fixed (patches 0054, 0055) |

## Missing

- The pages for fonts and the widget style (patch 0053) are not tested. They work for Dolphin and System Settings after a restart of the program. The notifications page has no sounds.
- The pages for night light, pointers, system sounds, autostart, users and default applications (patches 0059 to 0061) change the settings of Windows itself. Only the Users page is tested. Each has a button for the Windows page, because some things can only be changed there:
  - Night light: only on Windows versions where it is known to work, 26H2 included. Elsewhere the page shows the state. It must have been turned on once in Windows Settings.
  - Pointers: the color. The size is on the page (patch 0095). It uses a Windows function that Microsoft does not document, so an update of Windows can break it. Sounds: the sound of a single event.
  - Autostart: entries for all users and of Store apps are only shown.
  - Users: the picture, removing an account, and the name and password of a Microsoft account, which are kept online. New local accounts, administrator or standard, and the name and password of local accounts are on the page (patch 0096). Listing, creating and renaming a local account and making it an administrator work on the page. Changing a password is only tested by the CI.
  - Default applications: Windows lets only its own page change them. "Change" opens it at the right program.
- Window shadows from Plasma and sliding popup animations (patch 0056) work. The shadows are for the panel and popups of Plasma, and only while there is no blur behind them, because Windows draws one with the blur. Menus of Dolphin have none. `KWINDOWSYSTEM_NO_SLIDE=1` and `KWINDOWSYSTEM_NO_SHADOW=1` turn them off.
- Previews of minimized windows (patch 0057) work. A window has one only if it was used or previewed before it was minimized, otherwise its icon is shown. Protected windows, programs run as administrator and some Store apps always show the icon.
- Sounds of notifications: changed (patch 0049), not tested. The volume widget makes no sound. Notifications from other Windows apps stay Windows notifications unless `kfenetre-ctl notifications on` is used (not tested).

## Limits of the new features (from reading the code, most not tested)

**Start at sign-in**

- The Windows taskbar may show for a moment after signing in.
- KFenetre does not start with administrator rights (Run as administrator): every program opened from Plasma would have them too. If User Account Control is off, Windows gives every program those rights and KFenetre starts anyway.
- The helpers (shortcuts, tray, media, system monitor, window manager) are started again if they fail, up to three times until Plasma starts again.
- If the message bus (`dbus-daemon`) ends, Plasma starts again. Programs of KDE that are open then keep running, but without the parts that need the bus.
- If `kfenetre-session` itself crashes or is ended in the Task Manager, it starts again after a few seconds, with Plasma. Use the recovery hotkey or the Start Menu entry to end KFenetre.
- The window in front loses the keyboard when Plasma has started. Click it to go on typing.
- Hidden Mode frees the space of the Windows taskbar with its auto-hide setting. Windows offers auto-hide only for a taskbar at the bottom, so KFenetre frees the space itself if yours is at the top or at a side. All four edges work in the virtual machine, also when the position is changed while Plasma runs.
- In Hidden Mode, Windows Terminal keeps two pixels free around a maximized window. It does so whenever the Windows taskbar hides itself.

**Languages**

- KFenetre follows the first language in the Windows language list. Plasma itself is translated by KDE: about 37 languages are nearly complete, 25 are partly in English and the others are mostly in English.
- Our own texts are complete in 54 languages. Most of what KDE had not translated was translated by AI and needs readers. Upper Sorbian, Interlingue, Sanskrit and Uyghur need them most.
- Region & Language: Qt on Windows takes one format for numbers, dates and currency together. If only the formats were changed, some GTK programs started from Plasma may show English.
- Uyghur stays left to right, because Qt has no Uyghur texts.
- The command-line help and the log lines of `kfenetre-session`, and everything that `kfenetre-ctl` prints, are in English on purpose. The message boxes of `kfenetre-session` and the sensor names of the system monitor use the language of Plasma.

**Widgets**
- Restart and Shut down are refused while another person is signed in, so that their programs are not closed by force. Pending Windows updates are not installed by these entries.
- Sleep on PCs with Modern Standby turns the screen off with a call that Microsoft does not document.
- Volume: no level above 100 %, cannot move an app to another device.
- Network folders (`\\server\share`): open in Dolphin when you type the address (patches 0088 and 0111). Dolphin does not search the network for PCs, and Windows asks for a password only in Explorer.
- Network: connects only to networks Windows has saved. Listing Wi-Fi networks needs Windows location access on recent versions.
- Bluetooth: shows paired devices. Pairing and connecting open the Windows settings.
- Brightness: some monitors do not answer over DDC/CI and are not listed.
- System monitor: no temperatures, no graphics card, no list of processes. "Open System Monitor" opens Task Manager. The processor speed may stay at its nominal value.
- Choosing the default audio device and the power mode uses undocumented Windows calls.

**Clipboard history**
- Kept in memory only, unless "Save history" is turned on. That takes effect at the next start of Plasma.
- Content that apps mark as private is not recorded. An app that does not mark passwords is recorded.
- No Meta+V shortcut by default. "Clear History" also empties the Windows clipboard.

**Files (Dolphin and the desktop)**
- The names of file types are in English.
- A folder with a junction or a link to a folder in it cannot be moved to another drive, or into a folder of the same name. Dolphin shows a message and leaves it where it is, because the files behind the link would be moved too. Copy it, then delete the original.
- Folders opened from the desktop open in Explorer.

**Keyboard shortcuts**
- Win opens the launcher and Win+1 to 9 the task manager entries. In Hybrid Mode, Win+E, Win+I and Alt+Space stay with Windows; in Hidden Mode they open Dolphin, System Settings and KRunner. Typing on the desktop opens KRunner. Alt+F2 does too. It finds programs, settings, files, folders and commands, but does not calculate. Other Windows combinations stay with Windows. System Settings > Shortcuts can change this.
- They do not work while a program run as administrator is in front. Win then opens the Start menu.
- System Settings cannot record a combination that Windows or Plasma already uses.

**Window tiling (`kfenetre-wm`)**
- Off by default. Switch it on in "KFenetre (Options)". It takes effect at once.
- The names and default keys are those of KWin, and System Settings > Shortcuts lists them under KWin. Alt+F4 stays with Windows. Win+T no longer goes to the Windows taskbar.
- Windows of programs run as administrator cannot be moved.
- Tested in a virtual machine with one screen, in both modes. Moving windows to another screen is not tested.
- The neighbours of a tiled window get their new size when you release the mouse, not while you drag. A window that you drag out of its tile gets its old size back when you release it.
- It waits while FancyZones (PowerToys), GlazeWM or komorebi runs, because they use the same keys.
- Snapping with the mouse at the edge of the screen is still that of Windows. Windows does not know about the tiles, so its Snap groups do not include them.
- Not there yet: window rules, moving windows with Meta and the mouse, the overview, virtual desktops of KWin and its other effects.

**Wobbly windows**
- Off by default. Switch them on in "KFenetre (Options)", under window tiling. They need the window tiling.
- Tested in a virtual machine with a real graphics card and one screen, with KDE and Windows programs. Moving windows to another screen is not tested.
- While you move a window, a live picture of it bends and the window itself is hidden. It comes back when it has settled.
- If `kfenetre-wm` crashes or hangs, a second small process shows the window again. "KFenetre (Restore Taskbar)" does it too.
- Only moving a window makes it wobble. Resizing, maximizing and the keyboard do not.
- They rest while Windows animations are off, in battery saver and in a remote session.
- Windows of programs run as administrator do not wobble.
- They use functions of Windows that Microsoft does not document. If an update of Windows changes those, windows move as usual.

**Windows theme**
- Only light or dark mode and the accent color are the same in Windows and in Plasma. The other colors, sounds, fonts and pointers are not. A choice made in System Settings changes Windows too (patch 0099). A high contrast theme of Windows is never changed.
- High contrast: Breeze Light or Breeze Dark, whichever is closer, not the exact colors of the contrast theme.
- Turning transparency effects on or off reaches Plasma after up to five seconds.
- Turned off without an earlier choice of KDE colors, Plasma keeps the colors it has at that moment.

**Windows and desktop**
- Peek at Desktop and Minimize All cannot minimize programs run as administrator.
- Screens are numbered by their Windows device name. Moving a cable to another port, or choosing another main screen, renumbers them, and with them their wallpapers and widgets.
- Tray icons may lose their "always show" setting between sessions.
- Blur needs Windows 11 22H2 or later with transparency effects on. Without it, popups are opaque. `KWINDOWSYSTEM_NO_BLUR=1` turns it off; `PLASMA_NO_DWM_THUMBNAILS=1` turns previews off, `PLASMA_NO_MINIMIZED_PREVIEWS=1` only those of minimized windows.

## Development notes

- A tool that runs in Windows session 0 cannot show anything on the desktop or reserve screen space. Start Plasma in the logged-in user's session.
- KDE's Craft binary cache has no libplasma, plasma-workspace or plasma-desktop. They are built from source.
- With Qt's default Windows 11 style, selected items in Dolphin became invisible. `tools\run-kapp.cmd` sets `QT_STYLE_OVERRIDE=windowsvista`, except for Dolphin and System Settings: they load `src/platformtheme`, which takes fonts, style, icons and colors from KDE's settings (not tested). Do not set it for plasmashell: every widget then fails to load.
