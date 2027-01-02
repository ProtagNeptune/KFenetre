# KFenetre

KFenetre runs the **KDE Plasma 6.8.4 desktop on Windows 11 26H2**, with Hybrid Mode and Hidden Mode. Explorer is kept running underneath.

It is early software. Try it in a virtual machine first.

## Modes

- **Hybrid Mode:** Explorer's taskbar stays. Plasma adds its desktop, and its panel at the opposite edge of the screen.
- **Hidden Mode:** Plasma's panel takes the place of Explorer's taskbar, which is hidden as soon as the panel is there and comes back when Plasma ends. Nothing is changed for good.

The panel follows when you change the mode or move the Windows taskbar. Once you move it to another edge yourself, it stays there. If you put both at the same edge, the panel sits next to the taskbar.

KFenetre always runs on top of Windows. It does not replace Explorer as the Windows shell.

**Start at sign-in:** tick "Start KFenetre when I sign in" in the installer or in the options. After three failed starts in a row, KFenetre no longer starts by itself, and you get the normal Windows desktop.

**To get Explorer back:** press **Ctrl+Alt+Shift+E** in a KFenetre session, or use "KFenetre (Restore Taskbar)" in the Windows Start menu, or create an empty text file named `restore-explorer.txt` in the folder `%LOCALAPPDATA%\kfenetre`.

## Status (2 January 2027)

Built from Plasma 6.8.4, KDE Frameworks 6.33.0 and Qt 6.12.1.

"Works" means that it worked in a Windows 11 26H2 virtual machine between 30 December 2026 and 2 January 2027: one screen, no sound, French Windows. Effects such as blur and wobbly windows were tested in a second virtual machine that uses a real graphics card. Nothing has been tested on a real PC.

| Piece | State |
| --- | --- |
| Panel, clock, application launcher with search, Windows key | works |
| Task manager for Windows apps, Dolphin, system tray with Windows tray icons | works |
| Maximized windows stop at the panel; Hidden Mode; recovery hotkey; restart after a crash | works |
| The Windows taskbar at any of the four edges, also when it is moved while Plasma runs | works |
| Apps opened from Plasma stay open when the session ends | works |
| Tray popup position; light or dark mode and accent color the same in Windows and Plasma, both ways; adding, renaming and promoting a local account on the Users page | works |
| Programs with a text window (Command Prompt, PowerShell) opened from the launcher or KRunner | works |
| Store apps come to the front and have their icon in the panel | works |
| Wallpaper set in Windows, shown on the desktop | works |
| Tray widgets: volume, battery, network, Bluetooth, brightness | they open; not tested with real devices |
| More widgets: clipboard history, clocks, and others | works; media player and notifications not tested |
| More System Settings pages, colors and icons that follow Windows | works |
| System monitor widgets | processor, memory, disks and network work; no temperatures or graphics card |
| Shortcuts that leave Windows its own keys | works |
| Window tiling with the keyboard, a tile editor and Shift + drag, as in KWin (off by default) | works; several screens not tested |
| Wobbly windows, as in KWin, for KDE and Windows programs (off by default) | works; several screens not tested |
| All 105 languages of KDE. Our own texts (304) are translated in 54 of them and partly in 45 more; the rest is in English | French works; the others not tested |
| Dolphin: Recycle Bin, other drives, junctions, network folders by address | works; Windows shortcuts and OneDrive files not tested |
| Live window previews | works |
| Blur and shadows of panels and popups | works |
| Sliding animations of popups, last picture of minimized windows | not tested |
| KDE app notifications shown by Plasma | not tested |
| Several screens, sleep and wake, full-screen games | not tested |
| Start at sign-in | works |
| Updating, also while Plasma runs | works |
| Uninstalling, also while Plasma runs: the Windows taskbar comes back, the settings files stay | works |

See [docs/known-issues.md](docs/known-issues.md).

## Install

The installer and a zip are on the [Releases page](https://github.com/ProtagNeptune/KFenetre/releases). Every change in `main` makes a new release, named after its date, such as `2026.12.31`. A second one on the same day is `2026.12.31-1`. To build it yourself, see [docs/building.md](docs/building.md). The installer works per user and needs no administrator rights.

The installer first asks for its language, with the one of Windows already chosen. Then it asks which mode to use. Hidden Mode is the default. It can also download and install the latest [UniGetUI](https://github.com/Devolutions/UniGetUI) as the app store of the panel, if you tick that box. The installer of UniGetUI may ask for administrator rights to install the Visual C++ package of Microsoft. UniGetUI is not part of KFenetre and has its own entry in the list of installed programs. Without it, the panel has the Microsoft Store.

The last page has a box to start KFenetre at once.

The Windows Start menu then has three entries:

- **KFenetre (Start Plasma)** starts Plasma in the mode you chose. While it runs, the Windows key opens Plasma's own launcher.
- **KFenetre (Options)** changes the mode, the start at sign-in, whether Plasma shows the notifications of Windows programs, whether it follows the Windows theme (light or dark, accent color), window tiling with the shortcuts of KDE, and wobbly windows.
- **KFenetre (Restore Taskbar)** ends Plasma and brings the Windows taskbar back.

## How it works

Plasma's code is built from the official sources plus small patches, kept in [patches/upstream/](patches/upstream/) (numbers 0001 to 0111). Windows-specific programs and plugins are in [src/](src/). See [docs/architecture.md](docs/architecture.md).

The platform-neutral cores and their tests build on any system:

```sh
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Credits

KFenetre was started by [Inokinoki](https://github.com/Inokinoki/KFenetre). This fork also uses code from other Plasma ports for Windows: see [CREDITS.md](CREDITS.md). Plasma, KDE Frameworks and the applications are made by the [KDE community](https://kde.org).

## License

Each file names its license in an SPDX line. KFenetre's own programs are mostly GPL-2.0-or-later. See [LICENSES/](LICENSES/README.md). The other software in a built package is listed in [docs/third-party.md](docs/third-party.md).
