# KFenetre

KFenetre runs the **KDE Plasma 6 desktop on Windows 11**. Explorer keeps running underneath.

It is early software. Try it in a virtual machine first.

## Modes

- **Hybrid Mode:** Explorer's taskbar stays. Plasma adds its desktop and panel. Today Plasma's panel covers Explorer's taskbar and both show through, so Hidden Mode looks better.
- **Hidden Mode:** Explorer's taskbar is hidden while Plasma runs, and comes back when it ends. Nothing is changed for good.

KFenetre always runs on top of Windows. It does not replace Explorer as the Windows shell.

**Start at sign-in:** tick "Start KFenetre when I sign in" in the installer or in the options. After three failed starts in a row, KFenetre no longer starts by itself, and you get the normal Windows desktop.

**To get Explorer back:** press **Ctrl+Alt+Shift+E** in a KFenetre session, or use "KFenetre (Restore Taskbar)" in the Windows Start menu, or create the file `%LOCALAPPDATA%\kfenetre\restore-explorer.flag`.

## Status (31 December 2026)

Built from Plasma 6.8.4, KDE Frameworks 6.33.0 and Qt 6.12.1.

"Tested" means one run of an early package in a Windows 11 virtual machine on 30 December 2026. Nothing has been tested on a real PC with this package.

| Piece | State |
| --- | --- |
| Panel, clock, application launcher with search, Windows key | tested |
| Task manager for Windows apps, Dolphin, system tray with Windows tray icons | tested |
| Maximized windows stop at the panel; Hidden Mode; recovery hotkey; restart after a crash | tested |
| Apps opened from Plasma stay open when the session ends | not tested |
| Fixes for Store apps (focus, icon), tray popup position | not tested |
| Wallpaper set in Windows, shown on the desktop | not tested |
| Tray widgets: volume, battery, network, Bluetooth, brightness | not tested |
| More widgets: clipboard history, notifications, media player, clocks, lock and log out, and others | not tested |
| More System Settings pages, live colors and icons | not tested |
| System monitor widgets (processor, memory, disks, network) | not tested |
| Shortcuts that leave Windows its own keys | not tested |
| All 105 languages of KDE. Our own texts (about 200) are translated in 54 of them and partly in 45 more; the rest is in English | not tested |
| Dolphin: Recycle Bin, junctions, Windows shortcuts, OneDrive files | not tested |
| Blur, shadows and sliding animations of panels and popups, live window previews, last picture of minimized windows | not tested |
| KDE app notifications shown by Plasma | not tested |
| Several screens, real graphics cards, sleep and wake, full-screen games | not tested |
| Start at sign-in | not tested |
| Uninstalling and updating | not tested |

"Not tested" work may not even build yet. See [docs/known-issues.md](docs/known-issues.md).

## Install

There is no public release yet. CI produces a zip and an installer: see [docs/building.md](docs/building.md). The installer works per user and needs no administrator rights.

The installer asks which mode to use. Hidden Mode is the default.

The Windows Start menu then has three entries:

- **KFenetre (Start Plasma)** starts Plasma in the mode you chose. While it runs, the Windows key opens Plasma's own launcher.
- **KFenetre (Options)** changes the mode, the start at sign-in, whether Plasma shows the notifications of Windows programs, and whether it follows the Windows theme (light or dark, accent color).
- **KFenetre (Restore Taskbar)** ends Plasma and brings the Windows taskbar back.

## How it works

Plasma's code is built from the official sources plus small patches, kept in [patches/upstream/](patches/upstream/) (numbers 0001 to 0077). Windows-specific programs and plugins are in [src/](src/). See [docs/architecture.md](docs/architecture.md).

The platform-neutral cores and their tests build on any system:

```sh
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Credits

KFenetre was started by [Inokinoki](https://github.com/Inokinoki/KFenetre). This fork also uses code from other Plasma ports for Windows: see [CREDITS.md](CREDITS.md). Plasma, KDE Frameworks and the applications are made by the [KDE community](https://kde.org).

## License

Each file names its license in an SPDX line. KFenetre's own programs are mostly GPL-2.0-or-later. One file is GPL-2.0-only. See [LICENSES/](LICENSES/README.md). The other software in a built package is listed in [docs/third-party.md](docs/third-party.md).
