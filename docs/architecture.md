# KFenetre architecture

## Rules

1. **Stay close to upstream.** Plasma is built from the official sources. Changes are patches in `patches/upstream/`, guarded for Windows where practical. New Windows code goes into `src/` or into new files added by a patch.
2. **C++ with Qt 6 and KDE Frameworks 6, CMake.** No .NET. No code from GPL-3.0-only projects.
3. **Testable core.** Logic that does not need Windows is separate and has unit tests in `tests/`.
4. **On top of Windows.** Explorer keeps running in every mode.

## Processes

| Process | Source | Role |
| --- | --- | --- |
| `kfenetre-session` | `src/session` | Starts the launcher script, restarts a crashed shell and helpers that fail, returns to Explorer after repeated crashes, recovery hotkey Ctrl+Alt+Shift+E |
| `plasmashell` | plasma-workspace with patches | Desktop, panel, widgets |
| `kfenetre-tray` | `src/tray` | Receives Windows tray icons and publishes them as StatusNotifierItems; also runs the watcher (`--watcher`). Its hidden window has the class of the Windows taskbar, so it also gets other messages for the taskbar and passes them on to Explorer |
| `kfenetre-globalaccel` | `src/globalaccel` | Global shortcuts, including the Windows key |
| `kfenetre-wm` | `src/wm` | Window tiling, tile editor and the window shortcuts of KWin (off by default). It only moves windows. Windows still draws them, and Explorer still runs. Also the wobbly windows, see below |
| `kfenetre-mprisbridge` | `src/mprisbridge` | Publishes Windows media sessions as MPRIS players |
| `kfenetre-sysstats` | `src/sysstats` | Processor, memory, disk and network numbers for the system monitor widgets |
| `kfenetre-options` | `src/options` | Window for the mode, the start at sign-in, the notifications of Windows programs, the Windows theme, window tiling and wobbly windows |
| `kfenetre-toastmirror` | `src/toastmirror` | Shows notifications of Windows programs in Plasma (off by default) |
| `kfenetre-appsync` | `src/apps` | Turns Start menu and Store apps into `.desktop` files; starts Store apps |
| `kfenetre-ctl` | `src/tools/kfenetre-ctl` | Status, start, stop, restore Explorer, dump |
| `dbus-daemon` | D-Bus | Private session bus used by all of the above |

`tools/launch-plasmashell.cmd` sets the environment and starts the helpers. `plasmashell`, `kfenetre-tray`, `kfenetre-globalaccel` and, if it is switched on, `kfenetre-wm` are started by a second `kfenetre-session` process (`--run-launcher-shell`), which watches them.

## Plugins

| Source | What |
| --- | --- |
| `src/wallpaper` | Wallpaper type `org.kfenetre.windowswallpaper`: shows the wallpaper set in Windows and follows changes. Default for new desktops. Works in the virtual machine |
| `src/applets-backends` | Tray widgets for volume, battery, network, Bluetooth, brightness. One plugin each; slow Windows calls run on worker threads. Not tested |
| patch 0019 | KWindowSystem plugin for Windows: blur behind windows |
| patch 0056 | Sliding popups, and shadows for windows without blur |
| patch 0020 | Live window previews through DWM, opaque fallback without blur. The previews work in the virtual machine |
| patch 0057 | A small picture of the last windows used, kept in memory only, shown while they are minimized |
| patch 0026 | Clipboard history without Wayland. Works in the virtual machine |
| patch 0027 | KDE notifications go to Plasma while it runs, else to Windows. Not tested |
| patches 0059 to 0061 | Pages of System Settings that change Windows itself: autostart, users, default applications, pointers, sounds, night light. Work in the virtual machine |
| patches 0062, 0099 and 0104 | The same theme in Windows and Plasma, see below. Both directions work in the virtual machine. 0104 marks the matching theme in Quick Settings, which works there too |
| patch 0105 | `plasmashell` loads the icon engine of KDE, which gives the Breeze icons the color of the text, and uses KDE's style for plain QML controls. The platform theme does both on Linux. Works in the virtual machine |
| patch 0086 | The edge of the first panel: opposite the Windows taskbar in Hybrid Mode, in its place in Hidden Mode. Both work in the virtual machine |
| patch 0083 | At the start, the desktop of Explorer stays visible until the one of Plasma is loaded. Works in the virtual machine |
| patch 0082 | Without a window in front, and with Windows+D, the desktop of Plasma gets the keyboard, not the hidden desktop of Explorer. A click on the desktop also gives it the keyboard. Works in the virtual machine |
| patches 0063 and 0079 | Popups and the menus of the panel get the keyboard and give it back to the program used before. Tested with the launcher |
| patch 0081 and `src/exitguard` | A KDE program really ends when it is closed. Windows ends the D-Bus thread before the libraries, and some of those wait for it. Tested by `test_exitguard` |
| patch 0096 and `src/accounts` | Changes to accounts on the Users page. Only `kfenetre-accounts.exe` gets administrator rights, for one change, after Windows has asked. The request goes through a pipe for this user and administrators, because it can contain a password. It refuses the built-in accounts and the last administrator, and loads libraries only from System32. Changing a password needs no administrator: Windows checks the current one. The helper is tested by `test_accounts` in the CI, the page works in the virtual machine for listing, creating and renaming accounts and for making an administrator |
| patches 0064, 0076 and 0077 | Running programs notice changes that other KDE programs make to the settings and the icon theme, and new widgets and wallpapers. The settings and the icons work in the virtual machine |
| patch 0107 | The panel leaves its floating state when a window is maximized or touches it. Works in the virtual machine |
| patch 0112 | Name and icon of Explorer windows in the task manager, also while Explorer is busy |
| patch 0113 | The desktop and the panels follow their screen when its scale factor or size changes |
| patch 0114 | The window in front keeps the keyboard while Plasma starts |
| patch 0115 | The calculator of KRunner, with the small engine in `src/core/calculator.h` instead of libqalculate |
| patch 0116 | Names of file types in the language of Plasma |
| patches 0106 and 0108 to 0111 | Dolphin: refreshes after the bin was emptied, moves folders to another drive, notices changes in the top folder of a drive, keeps its size when it was maximized, and stays usable while the address of a server is typed |
| patch 0065 | Right-click menus of the desktop and the panel, in the Breeze style. Work in the virtual machine |
| patch 0066 | No panel buttons for the Start menu and search of Windows. Works in the virtual machine |
| patch 0067 | Place of the desktop and the panel among the windows: Windows+D, menus of the Windows taskbar, no "full-screen program". Works in the virtual machine |

## Other folders in `src/`

| Folder | State |
| --- | --- |
| `core` | Mode, Windows build number, Windows key logic, rules for the Windows theme |
| `explorer` | Hides and restores Explorer's taskbar |
| `appbar` | A demo program and the LayerShellQt stand-in header. The panel's screen reservation is done in the patched plasma-workspace |
| `windowsystem`, `private-api`, `notifications`, `runners` | Empty placeholders |

## Modes

`kfenetre-session [--mode hybrid|hidden]`. Without `--mode`, it reads `Mode` from `%LOCALAPPDATA%\kfenetre\session.ini`, which the installer and `kfenetre-options` write. In Hidden Mode Explorer keeps running. As soon as Plasma has a visible panel that keeps its own space, or 20 seconds after its first window if there is none, the taskbar is set to auto-hide and its windows are hidden. They are restored at the end. A slow start therefore never leaves the user without a taskbar. If an earlier `kfenetre-session` was killed, the next one first ends the programs of Plasma that it left behind. `KFENETRE_MODE` is `hybrid` by default.

Explorer stays the Windows shell in both modes. Registering Plasma as the shell is not a goal: the user would see the same desktop, and Windows notifications, startup programs, virtual desktops and parts of Store apps would have to be replaced.

`tools/autostart.ps1 -Action On|Off|Status` starts KFenetre at sign-in, with a scheduled task of the user, or the startup list of Windows if the task is refused. The installer has a box for it. Every start counts as failed in `%LOCALAPPDATA%\kfenetre\failed-starts.txt` until Plasma has run for two minutes. A sign-out does not count. After three failures, `kfenetre-session --autostart` shows a message and does not start Plasma. A start by hand that lasts two minutes resets the count.

## Windows theme

Light or dark mode and the accent color are the same in Windows and in Plasma, wherever the user changes them. The option is `FollowWindowsTheme` in `session.ini`. If it was never set, it is on, unless the user already chose KDE colors. `plasmashell` (patch 0062) listens to the theme messages of Windows and writes KDE's normal settings: Breeze Light or Breeze Dark, the accent color, and a dark or light Plasma style if the Windows taskbar differs from the apps. Icons and Plasma style change only while they are Breeze. The rules are in `src/core/themepolicy.h`.

The user's own settings are kept in `%LOCALAPPDATA%\kfenetre\windows-theme.ini` and come back when the option is turned off. If they had no colors, Plasma stays as it looks. That file also says what was written last: if the color scheme, accent color or Global Theme is something else, the user chose it in System Settings, and Windows gets the same mode and accent color (patch 0099). If Windows differs from what the file says, the user changed it there. The last light and the last dark color scheme that the user chose are used again after a change in Windows. The accent color is set with a function of `uxtheme.dll` that Microsoft does not document, the one that the Settings of Windows use.

## Wobbly windows

Nothing is loaded into other programs. When a window starts to move, `kfenetre-wm` shows a live picture of it in a window of its own just above it. The picture is a grid of small parts that DirectComposition bends. The springs are those of KWin (`src/wm/wobblymesh.*`). The window itself is hidden and still moved by Windows, so snapping and the contents work as usual. When the springs have settled, the window is shown and the picture goes away.

A window must never stay hidden, whatever fails:

- Each hidden window carries the property `KFenetreHiddenWindow`, so any process can find and show it (`src/core/hiddenwindows_win.h`).
- `kfenetre-ctl --guard-windows` runs while the option is on. It shows the windows when `kfenetre-wm` ends or does not answer for three seconds (`src/core/windowguard_win.h`).
- `kfenetre-session` shows them at its start and end and whenever a helper ends. `kfenetre-wm` does at its start, `kfenetre-ctl restore` on request.
- Only Explorer can show them again. All of these go on trying, without waiting for it, while Explorer hangs or restarts.

## Build

`tools/ci-build.ps1` builds everything with KDE Craft and MSVC 2026. `tools/package.ps1` copies the needed DLLs, all plugins, QML modules and data into one folder, and Inno Setup turns it into an installer. See [building.md](building.md).
