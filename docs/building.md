# Building and running KFenetre

The normal way to build is GitHub Actions. A local build takes hours and much disk space.

## Build with CI

`.github/workflows/package.yml` runs `tools/ci-build.ps1` on a `windows-2025-vs2026` runner (limit: 6 hours).

It starts:
- by hand (**Actions**, "Package (Windows)", **Run workflow**, optional version number);
- on a push to the `ci-packaging` branch;
- on a `v*` tag, which also attaches the packages to a release. Read [third-party.md](third-party.md) before publishing one.

The result is one artifact with `KFenetre-<version>.zip` and `KFenetre-v<version>-Installer.exe`. When a build fails, the Craft logs are uploaded and the errors are listed in the run summary.

To save time, a build reuses three things from earlier builds: Craft's downloads, the built FFmpeg, and the compiled files of unchanged code ([sccache](https://github.com/mozilla/sccache), set up by [ccache-action](https://github.com/hendrikmuhs/ccache-action)). Releases use them too. GitHub keeps those of each branch apart, but every branch also sees those of `main`. It deletes caches that nobody used for a week, and the oldest ones above 10 GB. The next build then takes the full time again.

`.github/workflows/ci.yml` is separate and quick: it builds the platform-neutral cores and runs their tests on Linux, macOS and Windows.

## What `tools/ci-build.ps1` does

1. Installs Craft, with `ABI = windows-cl-msvc2026-x86_64` and `RelWithDebInfo`. KDE publishes its binary cache only for this compiler. While KDE rebuilds that cache, its package list is missing or incomplete. `tools/saved-packages.py` then uses the packages that an earlier build left in the download cache. GitHub keeps that cache apart for each branch, so a build also passes these packages on as the artifact `craft-packages`, for branches without a cache.
2. Copies the blueprints from `craft/blueprints/kde/`, applies `craft/blueprints/blueprint-edits.patch`, selects Plasma 6.8.4 and checks that Craft uses KDE Frameworks 6.33.0.
3. Builds the patched packages in order. FFmpeg is built without nonfree code and checked. Packages named in `craft/preinstall.txt` come from the binary cache.
4. Builds Dolphin, System Settings and the Breeze color schemes.
5. Builds KFenetre's programs and plugins. A tray widget or the media bridge that fails to build is left out with a warning.
6. Runs the unit tests, then `tools/package.ps1` and Inno Setup.

### Patch order

| Package | Patches |
| --- | --- |
| `kcoreaddons` | 0109 |
| `kconfig` | 0010, 0064, 0081, 0101 |
| `kglobalaccel` | 0001 |
| `kstatusnotifieritem` | 0012 |
| `kiconthemes` | 0076 |
| `kpackage` | 0077 |
| `sonnet` | 0085 |
| `libplasma` | 0002, 0009, 0020, 0028, 0057, 0063, 0074, 0102 |
| `kwindowsystem` | 0019, 0056, 0069 |
| `knotifications` | 0027, 0049 |
| `kio` | 0041, 0088, 0097, 0106, 0108, 0111, 0116 |
| `krunner` | 0014 |
| `plasma-activities-stats` | 0004 |
| `plasma5support` | 0005 |
| `kactivitymanagerd` | 0006 |
| `kglobalacceld` | 0008, 0045, 0087 |
| `plasma-workspace` | 0003, 0011, 0013, 0015, 0016, 0018, 0023, 0024, 0025, 0026, 0029, 0031, 0032, 0034, 0035, 0043, 0046, 0047, 0048, 0053, 0054, 0059, 0060, 0061, 0062, 0065, 0066, 0067, 0068, 0070, 0072, 0073, 0075, 0078, 0079, 0080, 0082, 0083, 0084, 0086, 0089, 0091, 0092, 0093, 0094, 0095, 0096, 0098, 0099, 0100, 0103, 0104, 0105, 0107, 0112, 0113, 0114, 0115 |
| `libksysguard` | 0044 |
| `milou` | none |
| `plasma-desktop` | 0007, 0017, 0022, 0030, 0037, 0042, 0055 |
| `dolphin` | 0040, 0050, 0090, 0110 |
| `systemsettings` | 0021, 0052, 0071 |
| `breeze` | 0051 |

The list in `tools/ci-build.ps1` is the reference. Patches are applied to the unpacked sources with `patch -p1 --binary -N`. Parts that would create dotfiles are dropped.

### Translations after an update of Plasma

KDE's translations come before ours. After a change of `$PlasmaTarget`, put the new source archives (`.tar.xz`) of plasma-pa, powerdevil, plasma-nm, bluedevil, plasma-desktop, plasma-workspace and kio in one folder and run:

```
python tools/update-translations.py --kde <folder>
```

A comment above each text in `po/*/kfenetre.po` says where its translation comes from. `KDE` and `AI` are replaced when KDE has another translation of the same text. `corrected` was changed on purpose and stays: the command lists those that differ from KDE's. To correct a translation, change only the text and run the script without options.

## Build on your own PC

This has not been tried on a clean machine.

You need Windows 11, Visual Studio 2026 with "Desktop development with C++", Git, Python, Inno Setup 6, and tens of GB of free disk space. Then:

```powershell
powershell -File tools\ci-build.ps1 -CraftRoot C:\CraftRoot
```

Craft needs a clean `PATH`: Git's `usr\bin` on it breaks the build.

To rebuild one patched package by hand, use `craft --no-cache --fetch --unpack <pkg>`, apply its patches in the work folder, then `craft --configure --make --install --qmerge <pkg>`. A plain `craft <pkg>` unpacks again and drops the patches. For plasma-workspace, first copy `sessionconfig_win.h` and `themepolicy.h` from `src/core` to a folder `kfenetre` in the work folder.

The programs under `src/` that need Qt or KDE are separate CMake projects (`globalaccel`, `tray`, `wallpaper`, `applets-backends`, `mprisbridge`, `options`, `sysstats`, `toastmirror`, `wm`, `runners/windowssearch`). Build them against the Craft folder as `tools/ci-build.ps1` does. `session`, `tools/kfenetre-ctl` and `apps` are built by the top-level project.

## Run

After installing the package, use the three entries in the Windows Start menu:

| Entry | What it does |
| --- | --- |
| KFenetre (Start Plasma) | starts Plasma in the chosen mode, and restarts it if it crashes |
| KFenetre (Options) | mode, start at sign-in, notifications of Windows programs, Windows theme |
| KFenetre (Restore Taskbar) | ends Plasma and brings the Windows taskbar back |

`runtime\bin\kfenetre-session.exe --mode hybrid|hidden` starts either mode. `runtime\bin\kfenetre-ctl.exe status` shows the state.

From a build folder:

```bat
tools\launch-plasmashell.cmd
tools\run-kapp.cmd dolphin.exe
```

The session watchdog gives up and returns to Explorer after 3 crashes in 30 seconds (`--max-crashes`, `--window`). Its recovery hotkey is Ctrl+Alt+Shift+E.

`kfenetre-ctl` has the commands `status`, `start`, `stop`, `restore`, `dump` and `notifications`.

### Notifications of Windows programs

`kfenetre-ctl notifications on` shows them in Plasma. It is off by default. Turning it on means that KFenetre reads the text of every notification of Windows programs, including messages, mail subjects and login codes, to show it in Plasma; it neither saves nor logs it.

- `kfenetre-ctl notifications exclude "<name>"` leaves a program out, before its text is read. `include` undoes it.
- `kfenetre-ctl notifications status` shows the state and whether Windows gives access.
- Turn on "Do not disturb" in the Windows settings, or each notification appears twice: once from Windows, once from Plasma.
- The setting is in `%LOCALAPPDATA%\kfenetre\kfenetre.ini`, section `[ToastMirror]`: `Enabled=1` and `Exclude=name|name`.

## First run

1. Run `kfenetre-appsync.exe` to list Windows and Store apps in the launcher. The installers do this.
2. The first two starts of Plasma set the icon theme and the pinned apps by themselves (`tools\first-run-config.ps1 -Auto`). They never replace a setting that is already there.
3. The desktop uses the Windows wallpaper. `tools\first-run-config.ps1 -Wallpaper <file>` sets another picture (close Plasma first).

## Logs

`%LOCALAPPDATA%\kfenetre\logs\` has one file per run of plasmashell. `KFENETRE_EXTRA_LOG` adds logging rules. Do not enable `qt.qml*`: it freezes the shell.

See also [known-issues.md](known-issues.md) and the old [m1-port-log.md](m1-port-log.md).
