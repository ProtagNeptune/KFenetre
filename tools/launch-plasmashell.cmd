@echo off
rem KFenetre Hybrid Mode launcher: runs Craft-built plasmashell next to Explorer.
rem Stop it with: taskkill /im plasmashell.exe /f   (Explorer is never touched.)
if not defined CRAFTROOT set "CRAFTROOT=C:\CraftRoot"
rem packaged layout: <install>\tools next to <install>\runtime
if exist "%~dp0..\runtime\bin\plasmashell.exe" for %%I in ("%~dp0..\runtime") do set "CRAFTROOT=%%~fI"
set "PATH=%CRAFTROOT%\bin;%CRAFTROOT%\dev-utils\bin;%PATH%"
set "QT_PLUGIN_PATH=%CRAFTROOT%\plugins"
set "QML_IMPORT_PATH=%CRAFTROOT%\qml"
set "QML2_IMPORT_PATH=%CRAFTROOT%\qml"
set "XDG_DATA_DIRS=%CRAFTROOT%\bin\data;%CRAFTROOT%\share"
rem Some KDE entries and shortcuts are only for a KDE desktop, others only for other desktops
set "XDG_CURRENT_DESKTOP=KDE"
rem Language: Plasma follows the languages and the regional format of Windows, unless plasma-localerc has a choice made in Plasma.
call "%~dp0language.cmd"
if not defined KFENETRE_MODE set KFENETRE_MODE=hybrid
rem First starts: icon theme, then desktop folder and pinned apps once Plasma has made its layout. Runs until it
rem has finished once, only adds settings that are not there yet, and so never replaces a choice of the user.
if not exist "%LOCALAPPDATA%\kfenetre\first-run-done" if exist "%~dp0first-run-config.ps1" powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0first-run-config.ps1" -Auto >nul 2>&1
set QSG_RHI_PREFER_SOFTWARE_RENDERER=1
rem NOTE: do NOT set QT_STYLE_OVERRIDE here: it also hits QtQuick Controls and breaks all QML applets ("module windowsvista is not installed"). Use run-kapp.cmd for Dolphin.
set "QT_FORCE_STDERR_LOGGING=1"
set "QT_ASSUME_STDERR_HAS_CONSOLE=1"
set "QT_LOGGING_TO_CONSOLE=1"
set "QT_MESSAGE_PATTERN=%%{time hh:mm:ss.zzz} %%{if-category}%%{category}: %%{endif}%%{message}"
set "QT_LOGGING_RULES=*.debug=false;kde.plasmashell.debug=true;kf.plasma.quick.debug=true%KFENETRE_EXTRA_LOG%"
rem A helper ends at once when one already runs in this session, so no check is needed here: starting PowerShell or
rem tasklist takes many seconds right after sign-in.
rem Programs started from Plasma begin in this folder: the user's own one, as with Explorer. After the last
rem %%~dp0, which a script started with a relative path would then look up here.
cd /d "%USERPROFILE%"
rem Windows media sessions as MPRIS players (media widget)
if exist "%CRAFTROOT%\bin\kfenetre-mprisbridge.exe" start "" /b "%CRAFTROOT%\bin\kfenetre-mprisbridge.exe"
rem sensors of the system monitor widgets (it measures only while a widget asks)
if exist "%CRAFTROOT%\bin\kfenetre-sysstats.exe" start "" /b "%CRAFTROOT%\bin\kfenetre-sysstats.exe"
rem notifications of Windows programs in Plasma: ends at once unless "kfenetre-ctl notifications on" was used
if exist "%CRAFTROOT%\bin\kfenetre-toastmirror.exe" start "" /b "%CRAFTROOT%\bin\kfenetre-toastmirror.exe"
rem keeps the launcher up to date when a program is installed or removed; a second one ends at once
if exist "%CRAFTROOT%\bin\kfenetre-appsync.exe" start "" /b "%CRAFTROOT%\bin\kfenetre-appsync.exe" --watch >nul 2>&1
rem Unique log per run: child apps (Dolphin...) inherit the handle and would block a fixed file next time.
if not exist "%LOCALAPPDATA%\kfenetre\logs" mkdir "%LOCALAPPDATA%\kfenetre\logs"
set "STAMP=%RANDOM%%RANDOM%"
set "KFLOG=%LOCALAPPDATA%\kfenetre\logs\plasmashell-%STAMP%.log"
rem Keep the helper watchdog in this job with the same environment as Plasma.
"%CRAFTROOT%\bin\kfenetre-session.exe" --run-launcher-shell <nul > "%KFLOG%" 2>&1
