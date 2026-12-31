# Licenses

The license of a file is the one named in its `SPDX-License-Identifier` line. This folder holds the texts.

| Identifier | Used by |
| --- | --- |
| `GPL-2.0-or-later` | Most helper programs and tests, the wallpaper type, parts of the tray widgets |
| `GPL-2.0-only` | `src/applets-backends/brightness/brightnessworker.cpp` |
| `GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL` | Volume widget QML |
| `LGPL-2.0-or-later` | Global shortcut helper, some widget QML, code added by patches |
| `LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL` | Tray and media bridges, task model, code added by patches |
| `BSD-2-Clause` | Craft blueprints |
| `MIT` | `.clang-format` files that some patches add |

`GPL-3.0-only` is listed here because the combined expression above names it.

The texts come from the [SPDX license list](https://github.com/spdx/license-list-data). The two `LicenseRef-KDE-*` texts come from the `LICENSES` folder of plasma-workspace 6.8.4.

These texts cover the files in this repository. A built package also holds many other programs and libraries. See [docs/third-party.md](../docs/third-party.md).

The repository is not yet fully [REUSE](https://reuse.software/) compliant: some files have no SPDX line.

## Reusing code

Keep the original SPDX and copyright lines, and add the source to [CREDITS.md](../CREDITS.md). Do not copy code from Ditto or Cairo (both GPL-3.0): KFenetre contains GPL-2.0-only code. ManagedShell is a design reference only; its license has not been checked.
