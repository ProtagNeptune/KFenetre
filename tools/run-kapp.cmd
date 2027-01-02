@echo off
rem Runs a Craft-built KDE app (dolphin, systemsettings, ...) with the same environment as the
rem Plasma session, so it joins the same D-Bus session. Usage: run-kapp.cmd <exe> [args]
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
rem Qt's windows11 style does not paint Dolphin's item selection (selected labels vanish); windowsvista does.
rem Dolphin and System Settings take their style from the KDE settings if our platform theme is there.
set "QT_STYLE_OVERRIDE=windowsvista"
if exist "%CRAFTROOT%\plugins\kfenetre-apps\platformthemes\kfenetre-platformtheme.dll" for %%E in (dolphin systemsettings) do if /i "%~n1"=="%%E" set "QT_STYLE_OVERRIDE="
rem Qt waits for the next refresh of a screen without a time limit. A virtual screen, such as one behind a USB dock,
rem sends none while nothing on it changes, and then no window is drawn any more.
if not defined QT_D3D_NO_VBLANK_THREAD set "QT_D3D_NO_VBLANK_THREAD=1"
set "QT_FORCE_STDERR_LOGGING=1"
set "QT_ASSUME_STDERR_HAS_CONSOLE=1"
set "QT_LOGGING_TO_CONSOLE=1"
set "QT_LOGGING_RULES=*.debug=false"
set EXE=%1
shift
"%CRAFTROOT%\bin\%EXE%" %1 %2 %3 %4 %5 %6 %7 %8 %9 > "%TEMP%\kapp-%EXE%.log" 2>&1
