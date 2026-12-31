@echo off
rem Opens the options of KFenetre: mode, start at sign-in, Windows notifications in Plasma.
rem Works with or without a running Plasma. Closes at once: the window does not need this one.
if not defined CRAFTROOT set "CRAFTROOT=C:\CraftRoot"
if exist "%~dp0..\runtime\bin\kfenetre-options.exe" for %%I in ("%~dp0..\runtime") do set "CRAFTROOT=%%~fI"
set "QT_PLUGIN_PATH=%CRAFTROOT%\plugins"
set "XDG_DATA_DIRS=%CRAFTROOT%\bin\data;%CRAFTROOT%\share"
call "%~dp0language.cmd"
start "" "%CRAFTROOT%\bin\kfenetre-options.exe"
