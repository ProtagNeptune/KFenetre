@echo off
rem Starts the KFenetre global shortcut daemon (needs to be in the same session/D-Bus as plasmashell).
if not defined CRAFTROOT set "CRAFTROOT=C:\CraftRoot"
rem packaged layout: <install>\tools next to <install>\runtime
if exist "%~dp0..\runtime\bin\plasmashell.exe" for %%I in ("%~dp0..\runtime") do set "CRAFTROOT=%%~fI"
set PATH=%CRAFTROOT%\bin;%CRAFTROOT%\dev-utils\bin;%PATH%
set QT_PLUGIN_PATH=%CRAFTROOT%\plugins
set XDG_DATA_DIRS=%CRAFTROOT%\bin\data;%CRAFTROOT%\share
rem Some KDE entries and shortcuts are only for a KDE desktop, others only for other desktops
set "XDG_CURRENT_DESKTOP=KDE"
start "" /b "%CRAFTROOT%\bin\kfenetre-globalaccel.exe"
