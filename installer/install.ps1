<#
 Install KFenetre for the current user (no admin rights, nothing under HKLM, Winlogon untouched).
   powershell -ExecutionPolicy Bypass -File install.ps1 [-Dest "$env:LOCALAPPDATA\Programs\KFenetre"] [-Mode hidden|hybrid] [-StartAtSignIn]
#>
param([string]$Dest = "$env:LOCALAPPDATA\Programs\KFenetre", [ValidateSet("", "hidden", "hybrid")][string]$Mode = "", [switch]$StartAtSignIn)
$ErrorActionPreference = "Stop"
$src = $PSScriptRoot
if ((Resolve-Path $src).Path -ne (Resolve-Path -ErrorAction SilentlyContinue $Dest).Path) {
    New-Item -ItemType Directory -Force $Dest | Out-Null
    # Update in place: stop the older version (and give Explorer's taskbar back) before its files are replaced.
    $updating = Test-Path -LiteralPath "$Dest\runtime\bin\plasmashell.exe"
    if ($updating) { & "$src\tools\stop-kfenetre.ps1" -Dest (Resolve-Path -LiteralPath $Dest).Path }
    robocopy "$src\runtime" "$Dest\runtime" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying runtime failed (robocopy $LASTEXITCODE): a file is in use or the disk is full. The installation is incomplete: run install.ps1 again." }
    robocopy "$src\tools" "$Dest\tools" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying tools failed (robocopy $LASTEXITCODE). Run install.ps1 again." }
    if (Test-Path "$src\LICENSES") { robocopy "$src\LICENSES" "$Dest\LICENSES" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null }
    # the licenses of the other software are in runtime\licenses
    Copy-Item "$src\uninstall.ps1", "$src\README.md", "$src\CREDITS.md" $Dest -Force -ErrorAction SilentlyContinue
    if ($updating) { Remove-Item -LiteralPath "$env:LOCALAPPDATA\kfenetre\failed-starts.txt" -ErrorAction SilentlyContinue }
}
# Start Menu entries
$Dest = (Resolve-Path -LiteralPath $Dest).Path
$sm = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs"
$sh = New-Object -ComObject WScript.Shell
function New-Link($name, $target, $arguments, $icon = $target) {
    $l = $sh.CreateShortcut("$sm\$name.lnk"); $l.TargetPath = $target; $l.Arguments = $arguments
    $l.WorkingDirectory = $Dest; $l.WindowStyle = 7
    if (Test-Path -LiteralPath $icon) { $l.IconLocation = "$icon,0" }  # icon of the program; none if the file is missing
    $l.Save()
}
# English names. The setup program has them in the language of the user (installer\languages.iss).
New-Link "KFenetre (Start Plasma)" "$Dest\runtime\bin\kfenetre-session.exe" ""
if (Test-Path -LiteralPath "$Dest\runtime\bin\kfenetre-options.exe") {
    New-Link "KFenetre (Options)" "$Dest\tools\options.cmd" "" "$Dest\runtime\bin\kfenetre-options.exe"
} else {
    Remove-Item -LiteralPath "$sm\KFenetre (Options).lnk" -ErrorAction SilentlyContinue
}
$settings = "$env:LOCALAPPDATA\kfenetre\session.ini"
if ($Mode -or -not (Test-Path -LiteralPath $settings)) {
    if (-not $Mode) { $Mode = "hidden" }
    New-Item -ItemType Directory -Force "$env:LOCALAPPDATA\kfenetre" | Out-Null
    Set-Content -LiteralPath $settings -Value "[Session]", "Mode=$Mode" -Encoding ASCII
}
# Works with or without a running session, and after a crash: asks the session to stop, then forces the taskbar back.
New-Link "KFenetre (Restore Taskbar)" "$Dest\runtime\bin\kfenetre-ctl.exe" "restore"
# Remove the shortcuts shipped by older versions and keep other entries in the folder.
$legacy = Join-Path $sm "KFenetre"
if (Test-Path -LiteralPath $legacy -PathType Container) {
    $oldLinks = "KFenetre (companion mode).lnk", "KFenetre (companion mode, simple).lnk", "KFenetre (hide Explorer taskbar).lnk",
        "KFenetre session (companion, watchdog).lnk", "KFenetre session (hide Explorer taskbar, watchdog).lnk",
        "KFenetre status and recovery.lnk", "Restore Explorer taskbar.lnk", "Uninstall KFenetre.lnk"
    foreach ($name in $oldLinks) { Remove-Item -LiteralPath (Join-Path $legacy $name) -ErrorAction SilentlyContinue }
    if (-not (Get-ChildItem -LiteralPath $legacy -Force)) { Remove-Item -LiteralPath $legacy }
}
# first-run: Start Menu apps for the launcher, then default config once plasmashell has written its own
$sync = "$Dest\runtime\bin\kfenetre-appsync.exe"
if (Test-Path $sync) { & $sync } else { & powershell -NoProfile -ExecutionPolicy Bypass -File "$Dest\tools\gen-start-menu-apps.ps1" }  # PowerShell script = fallback
if ($StartAtSignIn) { Write-Host "Start at sign-in: $(& "$Dest\tools\autostart.ps1" -Action On)" }
Write-Host "Installed to $Dest."
Write-Host "Start 'KFenetre (Start Plasma)' from the Start Menu. The icon theme is set at the first start; the desktop folder"
Write-Host "and pinned apps are set by themselves at the second start, and never replace your own settings."
Write-Host "To bring the Windows taskbar back, press Ctrl+Alt+Shift+E or use 'KFenetre (Restore Taskbar)'."
