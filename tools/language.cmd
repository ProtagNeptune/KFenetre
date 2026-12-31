@echo off
rem Sets LANGUAGE and LC_MESSAGES for KDE programs, only where needed. Called by launch-plasmashell.cmd and run-kapp.cmd.
rem   language.cmd             uses the languages of the Windows user
rem   language.cmd zh-Hant-HK  uses this Windows language instead (for tests)
rem 1. A language chosen in Plasma (plasma-localerc) wins, then a LANGUAGE variable that is already there.
rem 2. Most Windows names work as they are (de-DE, pt-BR, nb-NO). The ones below do not: KDE's folders have other names
rem    (zh_CN, sr@latin, ca@valencia), so KDE would show English, or Cyrillic instead of Latin.
rem 3. Regional formats without a Windows number ("English (Germany)", Asturian...) count as the "C" locale for gettext,
rem    which then translates nothing. LC_MESSAGES avoids that. It does not change dates and numbers.
rem Drop the values that an earlier launcher set: they are inherited when Plasma or a program is started from Plasma.
if defined KFENETRE_LANGUAGE_SET set "LANGUAGE="
if defined KFENETRE_LANG_SET set "LANG="
if defined KFENETRE_LC_MESSAGES_SET set "LC_MESSAGES="
set "KFENETRE_LANGUAGE_SET="
set "KFENETRE_LANG_SET="
set "KFENETRE_LC_MESSAGES_SET="
rem kfenetre-session gives the two values of Windows: right after sign-in, the ten programs that read them here take seconds.
rem They count once, so that a program started from Plasma later looks for itself.
set "KF_LANG="
set "KF_WINLANG=%KFENETRE_WINDOWS_LANGUAGE%"
set "KF_LCID=%KFENETRE_WINDOWS_LCID%"
set "KFENETRE_WINDOWS_LANGUAGE="
set "KFENETRE_WINDOWS_LCID="
if not "%~1"=="" (set "KF_LANG=%~1" & set "LANGUAGE=" & goto :map)
if exist "%LOCALAPPDATA%\plasma-localerc" for /f "usebackq tokens=1,* delims==" %%A in ("%LOCALAPPDATA%\plasma-localerc") do (
    if "%%A"=="LANGUAGE" set "LANGUAGE=%%B"& set "KFENETRE_LANGUAGE_SET=1"
    if "%%A"=="LANG" set "LANG=%%B"& set "KFENETRE_LANG_SET=1"
)
if defined KF_WINLANG (set "KF_LANG=%KF_WINLANG%" & goto :map)
rem Full paths: Craft and Git bring other programs called find
rem "Languages    REG_MULTI_SZ    zh-Hant-HK\0en-US": the first one counts
for /f "tokens=2,*" %%A in ('%SystemRoot%\System32\reg.exe query "HKCU\Control Panel\International\User Profile" /v Languages 2^>nul ^| %SystemRoot%\System32\find.exe "REG_MULTI_SZ"') do for /f "delims=\" %%L in ("%%B") do set "KF_LANG=%%L"
if not defined KF_LANG goto :end
:map
if defined LANGUAGE goto :locale
if /i "%KF_LANG:~0,7%"=="zh-Hant" set "LANGUAGE=zh_TW"
if /i "%KF_LANG:~0,7%"=="zh-Hans" set "LANGUAGE=zh_CN"
for %%T in (zh-TW zh-HK zh-MO) do if /i "%KF_LANG%"=="%%T" set "LANGUAGE=zh_TW"
for %%T in (zh-CN zh-SG zh) do if /i "%KF_LANG%"=="%%T" set "LANGUAGE=zh_CN"
if /i "%KF_LANG:~0,7%"=="sr-Latn" set "LANGUAGE=sr@latin:sr"
for %%T in (sr-Latn-BA sr-Latn-ME) do if /i "%KF_LANG%"=="%%T" set "LANGUAGE=sr@ijekavianlatin:sr@latin:sr"
for %%T in (sr-Cyrl-BA sr-Cyrl-ME) do if /i "%KF_LANG%"=="%%T" set "LANGUAGE=sr@ijekavian:sr"
if /i "%KF_LANG%"=="ca-ES-valencia" set "LANGUAGE=ca@valencia:ca"
if /i "%KF_LANG:~0,7%"=="uz-Cyrl" set "LANGUAGE=uz@cyrillic:uz"
if defined LANGUAGE set "KFENETRE_LANGUAGE_SET=1"
:locale
if defined LC_ALL goto :end
if defined LC_MESSAGES goto :end
if defined LANG goto :end
if not defined KF_LCID for /f "tokens=3" %%A in ('%SystemRoot%\System32\reg.exe query "HKCU\Control Panel\International" /v Locale 2^>nul ^| %SystemRoot%\System32\find.exe "REG_SZ"') do set "KF_LCID=%%A"
if not defined KF_LCID goto :end
rem The low 10 bits are the language: 0 means that the locale has only a name (1000, 0C00, 2000...)
set /a "KF_LCID=0x%KF_LCID% & 0x3FF" 2>nul
if "%KF_LCID%"=="0" set "LC_MESSAGES=%KF_LANG:-=_%"& set "KFENETRE_LC_MESSAGES_SET=1"
:end
set "KF_LANG="
set "KF_WINLANG="
set "KF_LCID="
