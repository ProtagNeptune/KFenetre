# Third-party software in the KFenetre package

This page lists what a KFenetre build ships and where its source is. It records facts and open questions. It is not legal advice.

**Basis.** The file list of the package built by CI on 30 December 2026 (commit `c99406b`, Plasma 6.8.4), the log of that build, and the current `tools/ci-build.ps1`, `tools/package.ps1` and `craft/preinstall.txt`. Later builds add more (Breeze color schemes, new widgets, new helpers), so check the list again for each release.

**Licenses in the tables.** They are the licenses the upstream projects publish. Only these were checked against sources or build output: the FFmpeg build options, the SPDX lines of six patched KDE tarballs, and the Qt module licenses on doc.qt.io. Check the others against each source tree before a release.

## What the build does about licenses

`tools/package.ps1` runs `tools/third_party.py` on every package.

1. It reads Craft's install database, which says which component installed each file. Libraries that the recipes name as dependencies are included too, because they can be linked into other files.
2. It takes the license and copyright files from the original source of each component and puts them in `runtime/licenses/<component>/`. The texts are kept in Craft's download folder, so later builds do not download the sources again.
3. It writes `runtime/licenses/THIRD-PARTY.txt` and `third-party.json`: version, source address, SHA-256 and patches of each component, and the commits of Craft, its recipes and KFenetre.
4. It reports program files that no component installed, and components without a license text, a source address or an entry in `tools/third-party.json`. Today this is a warning. `tools/ci-build.ps1 -LicenseCheck fail` makes it stop the build.

Both installers copy `runtime/licenses/`, `LICENSES/` and `CREDITS.md`.

For tags, or with the `sources` option of the packaging workflow, CI also makes `KFenetre-<version>-sources*.tar`: the original sources, Craft's patches and recipes, Craft itself and this repository. If one source is missing or has changed, the step fails and nothing is attached to the release.

A new component needs an entry in `tools/third-party.json`. Read its license first.

## Left out of the package

Checked on the package of 30 December 2026: the import tables of all 626 program files, the names inside them, and all QML files.

| Left out | Why nothing needs it |
| --- | --- |
| `qml/QtCharts`, Qt Charts libraries (GPL-3.0 only) | Only the Qt Charts QML plugin uses the libraries. No QML file or compiled QML outside that folder names `QtCharts`. |
| `plugins/qmllint`, `plugins/qmlls`, Qt QML Compiler library (GPL-3.0 only) | These plugins are the library's only users. The programs that load them (`qmllint`, `qmlls`) are not in the package. |
| GnuPG programs in `libexec` | `gpg` and `gpg-agent` start them, and neither is in the package. The GPGME library stays: Poppler needs it. |
| Clang analyzer scripts, gettext tools in `libexec` | Developer tools without the programs they need. |
| Batch files of Perl, Clang and Qt's build tools | Same. |
| `man`, `info`, `aclocal`, `pkgconfig`, `kdevappwizard`, `common-lisp`, `gettext*` and parts of `glib-2.0` in `bin/data`; `share/qt6/wayland` | Data for developers and for Unix. |

## Components

### Built from patched source

Source: the upstream tarball plus the patches in `patches/upstream/`.

| Component | Version | Patches | License | Upstream source |
| --- | --- | --- | --- | --- |
| plasma-workspace | 6.8.4 | 0003, 0011, 0013, 0015, 0016, 0018, 0023 to 0026, 0029, 0031, 0032, 0034, 0035, 0043, 0046 to 0048, 0053, 0054, 0059 to 0062, 0065 to 0068, 0070, 0072, 0073, 0075, 0078 to 0080, 0082 to 0084, 0086, 0089, 0091, 0092, 0093, 0094, 0095, 0096, 0098, 0099, 0100 | GPL and LGPL, per file | <https://download.kde.org/stable/plasma/6.8.4/> |
| plasma-desktop | 6.8.4 | 0007, 0017, 0022, 0030, 0037, 0042, 0055 | GPL and LGPL, per file | same |
| libplasma | 6.8.4 | 0002, 0009, 0020, 0028, 0057, 0063, 0074 | GPL and LGPL, per file | same |
| plasma5support | 6.8.4 | 0005 | LGPL, GPL | same |
| plasma-activities-stats | 6.8.4 | 0004 | LGPL | same |
| kactivitymanagerd | 6.8.4 | 0006 | GPL, LGPL | same |
| libksysguard | 6.8.4 | 0044 | LGPL, GPL | same |
| Milou (the results in KRunner) | 6.8.4 | none | GPL-2.0-only OR GPL-3.0-only, LGPL | same |
| kglobalacceld | 6.8.4 | 0008, 0045, 0087 | LGPL | same |
| systemsettings | 6.8.4 | 0021, 0052, 0071 | GPL | same |
| Breeze (style and color schemes) | 6.8.4 | 0051 | GPL, LGPL | same |
| Dolphin | 26.12.0 | 0040, 0050, 0090 | GPL, LGPL | <https://download.kde.org/stable/release-service/26.12.0/src/> |
| KConfig, KGlobalAccel, KStatusNotifierItem, KWindowSystem, KNotifications, KIO, KRunner, KIconThemes, KPackage, Sonnet | 6.33.0 | 0010 and 0064 and 0081 and 0101, 0001, 0012, 0019 and 0056 and 0069, 0027 and 0049, 0041 and 0088 and 0097, 0014, 0076, 0077, 0085 | mostly LGPL; the KWindowSystem plugin for Windows is GPL-2.0-or-later (0056) | <https://download.kde.org/stable/frameworks/6.33/> |
| Ocean sound theme (`bin/data/sounds/ocean`) | 6.8.4 | none; converted from `.oga` to `.wav` by `tools/ci-build.ps1` | CC-BY-SA-4.0 | <https://download.kde.org/stable/plasma/6.8.4/> |
| FFmpeg | 9.1 | build options changed by `craft/blueprints/blueprint-edits.patch` | GPL-3.0-or-later | <https://ffmpeg.org/releases/> |

FFmpeg is configured with `--enable-gpl --enable-version3 --enable-openssl`, without `--enable-nonfree`. `tools/ci-build.ps1` checks the license string in `avcodec` and stops on a nonfree build. KDE's cached FFmpeg is nonfree and must never be packaged.

### From KDE's Craft binary cache, or built by Craft without our patches

Craft may apply its own patches. They are part of the source. Craft's blueprints record the exact source address and patches of each package: <https://invent.kde.org/packaging/craft-blueprints-kde>.

| Family | Version | License | Upstream source |
| --- | --- | --- | --- |
| Qt (base, declarative, multimedia, location, positioning, speech, SVG, image formats, tools, translations, WebSockets, Qt5 compatibility) | 6.12.1 | LGPL-3.0 or GPL; bundled third-party code has its own licenses | <https://download.qt.io/official_releases/qt/6.12/6.12.1/> |
| Qt Shader Tools runtime | 6.12.1 | LGPL-3.0 or GPL-2.0; bundles glslang and SPIRV-Cross | same |
| Other KDE Frameworks, Breeze icons | 6.33.0 | mostly LGPL | <https://download.kde.org/stable/frameworks/6.33/> |
| Plasma Activities, KNightTime | 6.8.4 | GPL, LGPL | <https://download.kde.org/stable/plasma/6.8.4/> |
| Dolphin, kio-extras, ffmpegthumbs, libkexiv2, mobipocket | 26.12.0 | GPL, LGPL | <https://download.kde.org/stable/release-service/26.12.0/src/> |
| Kirigami Addons, QCoro, QCA | 1.16.2, 0.12.0, 2.3.12 | LGPL; QCoro is MIT | KDE and project pages |
| Poppler | 26.12.0 | GPL-2.0-only or GPL-3.0-only | <https://poppler.freedesktop.org/> |
| OpenSSL | 4.1.1 | Apache-2.0 | <https://www.openssl.org/> |
| D-Bus | 1.16.4 | AFL-2.1 or GPL-2.0-or-later | <https://dbus.freedesktop.org/> |
| x264, x265 | b35605a, 8f18e3a | GPL-2.0-or-later | VideoLAN; x265 project |
| Exiv2 | 0.28.9 | GPL-2.0-or-later | <https://exiv2.org/> |
| GnuPG, GPGME, libassuan, libgpg-error | 2.5.24, 2.3.1, 3.0.2, 1.56 | GPL-3.0-or-later (GnuPG), LGPL (libraries) | <https://gnupg.org/> |
| NSS, NSPR | 3.134 | MPL-2.0 | Mozilla |
| libheif | 1.23.7 | LGPL-3.0 | project page |
| GLib, FriBidi, gettext runtime, libssh, qrencode, TagLib, LAME | see build log | LGPL (TagLib also MPL-1.1) | project pages |
| ICU, SQLite, libcurl, libxml2, libxslt, Expat, libarchive, libzip, PCRE2, HarfBuzz, FreeType | see build log | permissive (Unicode, public domain, curl, MIT, BSD); FreeType is FTL or GPL-2.0 | project pages |
| Image, audio and video codecs: libaom, dav1d, SVT-AV1, libvpx, Opus, Vorbis, Ogg, WebP, AVIF, libjxl, OpenJPEG, libjpeg-turbo, libpng, libtiff, OpenEXR, Imath, lcms2, libass | see build log | permissive (BSD, MIT, ISC, IJG, libpng, libtiff) | project pages |
| Compression and others: zlib, bzip2, xz, Zstandard, Brotli, libb2, Highway, ZXing, libssh2, libpsl, inih, EditorConfig, ebook-tools, win-iconv | see build log | permissive; ZXing and Highway are Apache-2.0 | project pages |
| Hardware headers: nv-codec-headers, AMF, oneVPL | 12.1.14.0, 1.5.2, 2.14.0 | MIT | project pages |
| winpthreads (`libwinpthread-1.dll`) | with MinGW-w64 runtime 14.2.0 | MIT and BSD style | <https://www.mingw-w64.org/> |
| Microsoft Visual C++ runtime (`msvcp140*`, `vcruntime140*`, `vcomp140`) | from the CI image | Microsoft license, redistributable under the Visual Studio terms | not open source |
| Data: poppler-data, URW base35 fonts, iso-codes, DocBook DTD and XSL, shared-mime-info | see build log | poppler-data: GPL-2.0 and Adobe terms; fonts: AGPL-3.0 with a font exception; iso-codes: LGPL-2.1; DocBook: permissive; shared-mime-info: GPL-2.0-or-later | project pages |

KFenetre's own programs and widgets are in the package too. Their source is this repository. Code taken from other ports is listed in [CREDITS.md](../CREDITS.md).

## What a published build has to do

Read the license texts for the exact terms. In short:

| License | Main duties when giving out binaries |
| --- | --- |
| GPL-2.0 | Give the license text. Give the complete corresponding source, or a written offer valid for three years (section 3). |
| GPL-3.0 | Give the license text. Give the corresponding source, for a download by equivalent access next to the binaries (section 6). |
| LGPL-2.1, LGPL-3.0 | Give the texts and a notice. Give the library's source. Let users replace the library (separate DLLs help). |
| Apache-2.0 | Give the license text and any `NOTICE` file. |
| MPL-2.0 | Say where the source of the covered files is. |
| BSD, MIT and similar | Keep the copyright and license notices with the binaries. |
| Fonts, data, Microsoft runtime | Follow each one's own terms. |

"Corresponding source" includes the patches and the scripts that control the build: `patches/upstream/`, `craft/`, `tools/ci-build.ps1`, `tools/package.ps1`, `installer/`, and the Craft blueprints at the commit used.

A practical way to meet this:

1. Read the license report in the build log and fix every line of it.
2. Publish the source archive in the same release as the package.
3. Compare the licenses in `tools/third-party.json` with the texts in `runtime/licenses/`.
4. Keep the archives. Do not rely on KDE's binary cache or download servers to keep old versions.

A link to upstream alone may not be enough for the GPL parts.

## GPL-2.0-only and GPL-3.0 in one process

GPL-2.0-only code cannot be combined with code that is only under GPL-3.0, LGPL-3.0 or Apache-2.0 into one work. Whether loading plugins into one process makes one work is a legal question. This page does not answer it.

**GPL-2.0-only parts found:**

- `src/applets-backends/brightness/brightnessworker.cpp`, part of the brightness widget, which `plasmashell` loads. It comes from Plasma-in-Win11.
- Code adapted from plasma-windows and Plasma-in-Win11. `CREDITS.md` gives both projects as GPL-2.0. Where a file has no license line of its own, it is not clear whether "or later" is allowed.
- Nine GPL-2.0-only files in the plasma-workspace tarball (cursor theme and application style pages). These pages are not built on Windows today.
- Not checked: the source of the other components.

**GPL-3.0, LGPL-3.0 or Apache-2.0 parts that can be in `plasmashell`:**

| Part | License | When it loads |
| --- | --- | --- |
| Qt | LGPL-3.0 or GPL-2.0 | Always. The GPL-2.0 choice is compatible. |
| FFmpeg, through Qt Multimedia | GPL-3.0-or-later | Only if something uses Qt Multimedia. Not tested. |
| libheif, through the HEIF image plugin | LGPL-3.0 | Only if a HEIF image is opened. Not tested. |
| OpenSSL, through Qt's TLS plugin or FFmpeg | Apache-2.0 | On HTTPS requests if Qt picks OpenSSL over Windows Schannel. Not tested. |

So the two kinds can meet in `plasmashell`.

## Open questions

- Can the authors of the GPL-2.0-only code allow "or later"? Otherwise: move the brightness code to a separate process, or rewrite it.
- Does Qt's "GPL-2.0" option cover every Qt module and bundled part that is loaded?
- Which Microsoft runtime redistribution terms apply to files copied by the CI build?
- Are there patent concerns for the video codecs? The licenses above do not settle this.
