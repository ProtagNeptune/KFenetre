# Credits

KFenetre was started by [Inokinoki](https://github.com/Inokinoki/KFenetre). It builds on Plasma, KDE Frameworks and the applications made by the [KDE community](https://kde.org).

This fork also adapts code from other Plasma ports for Windows. Thank you to their authors.

## plasma-windows (GPL-2.0)

[ChPu437](https://github.com/ChPu437/plasma-windows) started this port. The code was taken from the [fork by MKKrisz](https://github.com/MKKrisz/plasma-windows), which adds many fixes. Files that state their own license keep it.

| Here | What | From | Authors |
| --- | --- | --- | --- |
| `patches/upstream/0017` | Pager without the Wayland task model, Shortcuts page | `patches/plasma-desktop` 0001, 0005 | ChPu437, MKKrisz |
| `patches/upstream/0018` | Plasma Style list, Colors, Icons and Global Theme pages | `patches/plasma-workspace` 0019, 0033, 0034 | MKKrisz |
| `patches/upstream/0019` | Blur behind windows | `patches/kwindowsystem` 0001, 0005 | ChPu437, MKKrisz |
| `patches/upstream/0020`, `0022` | Live window previews | `patches/libplasma` 0004 to 0006 | ChPu437, NekyuuYa, MKKrisz |
| `patches/upstream/0056` | Sliding popups | `patches/kwindowsystem` 0004 | MKKrisz |
| `patches/upstream/0057` | Idea of the picture cache for minimized windows (rewritten) | `patches/libplasma` 0005 | ChPu437 |
| `patches/upstream/0063`, `0079` | Keyboard focus of popups and menus (rewritten) | `patches/libplasma` 0007, 0008, 0011 | MKKrisz |
| `patches/upstream/0023` | Store app names and icons, window activation | `patches/plasma-workspace` 0018, 0026, 0027, 0029 and `patches/kwindowsystem` 0003 | MKKrisz |
| `patches/upstream/0024` | Choice of widgets, notifications without Wayland | `patches/plasma-workspace` 0002, 0003 | ChPu437 |
| `patches/upstream/0025` | Live colors and icon theme | `patches/plasma-workspace` 0020, 0031 | MKKrisz |
| `patches/upstream/0026` | Clipboard history without Wayland, and its privacy check | `patches/plasma-workspace` 0017 | MKKrisz |
| `src/apps/main_win.cpp` | App lookup by AppUserModelID | `patches/plasma-workspace` 0018 | MKKrisz |
| `src/toastmirror` | Windows notifications in Plasma (rewritten in C++) | `tools/toast-mirror.ps1` | MKKrisz |
| `src/tray/main.cpp` | Position of tray icons | `src/trayhost` | ChPu437, MKKrisz |
| `src/applets-backends` | Audio, battery, radio and Bluetooth calls | `src/applets/windowsplugin`, `src/applets/windowsnetplugin` | MKKrisz |

## Plasma-in-Win11 (GPL-2.0)

[Plasma-in-Win11](https://github.com/xXKuroiKenshiXx/Plasma-in-Win11) by xXKuroiKenshiXx is also based on plasma-windows.

| Here | What | From | Authors |
| --- | --- | --- | --- |
| `patches/upstream/0017` | Default launchers and favorites without Linux-only programs | `patches/plasma-desktop` 0003 | xXKuroiKenshiXx |
| `src/mprisbridge` | Windows media sessions as MPRIS players | `src/trayhost/mprisbridge` | xXKuroiKenshiXx |

## KWin (GPL-2.0-or-later)

| Here | What | From | Authors |
| --- | --- | --- | --- |
| `patches/upstream/0056` | Layout of the shadow tiles | [KWin](https://invent.kde.org/plasma/kwin) `src/scene/shadowitem.cpp` | Vlad Zahorodnii |
| `src/wm` | Rules of the tiles, tile editor, format of the saved tiles; names and default keys of the shortcuts | [KWin](https://invent.kde.org/plasma/kwin) `src/tiles`, `src/plugins/tileseditor`, `src/window.cpp`, `src/useractions.cpp`, `src/placement.cpp` | Marco Martin and the other authors of KWin |
| `src/wm/wobblymesh.*` | Springs of the wobbly windows and their five levels | [KWin](https://invent.kde.org/plasma/kwin) `src/plugins/wobblywindows` | Cédric Borgese |

The live picture of a wobbly window (`src/wm/livepicture_win.cpp`) uses functions of Windows that Microsoft does not document. ADeltaX described them in [these notes](https://gist.github.com/ADeltaX/aea6aac248604d0cb7d423a61b06e247). No code was taken from there.

## KDE translations

About half of the translations in `po/*/kfenetre.po` are the official ones of plasma-pa, powerdevil, plasma-nm, bluedevil and other KDE packages, by the KDE translation teams. Thank you to all of them. They come before our own, and each text is marked with its source. The other texts were translated by AI with their terms, and no fluent speaker has read them yet. Corrections are welcome.
