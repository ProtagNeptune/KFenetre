param([string]$Dest = $PSScriptRoot, [switch]$RemoveUserData)
$Dest = (Resolve-Path -LiteralPath $Dest -ErrorAction Stop).Path.TrimEnd('\')
# The whole folder is deleted below: refuse anything that is not a KFenetre installation (script copied elsewhere, wrong -Dest).
if (-not (Test-Path -LiteralPath (Join-Path $Dest "runtime\bin\plasmashell.exe")) -or -not (Test-Path -LiteralPath (Join-Path $Dest "tools\launch-plasmashell.cmd"))) {
    Write-Host "$Dest is not a KFenetre installation (runtime\bin\plasmashell.exe and tools\launch-plasmashell.cmd expected). Nothing was removed."
    exit 1
}
$autostart = Join-Path $Dest "tools\autostart.ps1"
if (Test-Path -LiteralPath $autostart) { & $autostart -Action Off | Out-Null }
# Stop the session first (it restores Explorer's taskbar), then everything else that runs from this installation.
$stop = Join-Path $Dest "tools\stop-kfenetre.ps1"
if (Test-Path -LiteralPath $stop) { & $stop -Dest $Dest } else {
    Get-Process kfenetre-session, plasmashell, kfenetre-tray, kfenetre-globalaccel, kfenetre-wm, kfenetre-mprisbridge, dbus-daemon -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and $_.Path.StartsWith("$Dest\", [StringComparison]::OrdinalIgnoreCase) } | Stop-Process -Force
}
if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) { Start-Process explorer }
$sm = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs"
Remove-Item -LiteralPath "$sm\KFenetre (Start Plasma).lnk", "$sm\KFenetre (Options).lnk", "$sm\KFenetre (Restore Taskbar).lnk" -ErrorAction SilentlyContinue
# Remove the shortcuts shipped by older versions and keep other entries in the folder.
$legacy = Join-Path $sm "KFenetre"
if (Test-Path -LiteralPath $legacy -PathType Container) {
    $oldLinks = "KFenetre (companion mode).lnk", "KFenetre (companion mode, simple).lnk", "KFenetre (hide Explorer taskbar).lnk",
        "KFenetre session (companion, watchdog).lnk", "KFenetre session (hide Explorer taskbar, watchdog).lnk",
        "KFenetre status and recovery.lnk", "Restore Explorer taskbar.lnk", "Uninstall KFenetre.lnk"
    foreach ($name in $oldLinks) { Remove-Item -LiteralPath (Join-Path $legacy $name) -ErrorAction SilentlyContinue }
    if (-not (Get-ChildItem -LiteralPath $legacy -Force)) { Remove-Item -LiteralPath $legacy }
}
if ($RemoveUserData) {
    # Only what KFenetre and its Plasma shell wrote. kdeglobals and other files shared with KDE apps (Kate, Okular...) are kept.
    $l = $env:LOCALAPPDATA
    Remove-Item -Recurse -Force "$l\kfenetre", "$l\plasmashell", "$l\kfenetre-config-backup-*" -ErrorAction SilentlyContinue
    Remove-Item -Force "$l\applications\kfenetre-*.desktop", "$l\menus\applications.menu", "$l\plasma-org.kde.plasma.desktop-appletsrc", "$l\plasmashellrc" -ErrorAction SilentlyContinue
    foreach ($d in "$l\applications", "$l\menus") {
        if ((Test-Path $d) -and -not (Get-ChildItem -Force $d)) { Remove-Item -Force $d -ErrorAction SilentlyContinue }
    }
}
# The name of the folder goes through a variable: cmd would replace a %NAME% in it
$env:KFENETRE_REMOVE = $Dest
Start-Process cmd -ArgumentList '/c ping -n 3 127.0.0.1 >nul & rmdir /s /q "%KFENETRE_REMOVE%"' -WorkingDirectory $env:TEMP -WindowStyle Hidden
Write-Host "Removed $Dest (user settings kept unless -RemoveUserData)."
