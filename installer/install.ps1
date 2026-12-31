<#
 Install KFenetre for the current user (no admin rights, nothing under HKLM, Winlogon untouched).
   powershell -ExecutionPolicy Bypass -File install.ps1 [-Dest "$env:LOCALAPPDATA\Programs\KFenetre"] [-StartAtSignIn]
#>
param([string]$Dest = "$env:LOCALAPPDATA\Programs\KFenetre", [switch]$StartAtSignIn)
$ErrorActionPreference = "Stop"
$src = $PSScriptRoot
if ((Resolve-Path $src).Path -ne (Resolve-Path -ErrorAction SilentlyContinue $Dest).Path) {
    New-Item -ItemType Directory -Force $Dest | Out-Null
    # Update in place: stop the older version (and give Explorer's taskbar back) before its files are replaced.
    if (Test-Path "$Dest\runtime\bin") { & "$src\tools\stop-kfenetre.ps1" -Dest (Resolve-Path $Dest).Path }
    robocopy "$src\runtime" "$Dest\runtime" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying runtime failed (robocopy $LASTEXITCODE): a file is in use or the disk is full. The installation is incomplete: run install.ps1 again." }
    robocopy "$src\tools" "$Dest\tools" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "Copying tools failed (robocopy $LASTEXITCODE). Run install.ps1 again." }
    if (Test-Path "$src\LICENSES") { robocopy "$src\LICENSES" "$Dest\LICENSES" /MIR /NFL /NDL /NJH /NJS /NP | Out-Null }
    # the licenses of the other software are in runtime\licenses
    Copy-Item "$src\uninstall.ps1", "$src\README.md", "$src\CREDITS.md" $Dest -Force -ErrorAction SilentlyContinue
}
# Start Menu entries
$sm = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs\KFenetre"
New-Item -ItemType Directory -Force $sm | Out-Null
$sh = New-Object -ComObject WScript.Shell
function New-Link($name, $target, $arguments) {
    $l = $sh.CreateShortcut("$sm\$name.lnk"); $l.TargetPath = $target; $l.Arguments = $arguments
    $l.WorkingDirectory = $Dest; $l.WindowStyle = 7; $l.Save()
}
$ps = "powershell.exe"
# English names. The setup program has them in the language of the user (installer\languages.iss).
New-Link "KFenetre (next to the Windows taskbar)" "$Dest\runtime\bin\kfenetre-session.exe" "--mode hybrid"
New-Link "KFenetre (replaces the Windows taskbar)" "$Dest\runtime\bin\kfenetre-session.exe" "--mode hidden"
New-Link "KFenetre status and recovery" "$Dest\runtime\bin\kfenetre-ctl.exe" "status"
# Works with or without a running session, and after a crash: asks the session to stop, then forces the taskbar back.
New-Link "Restore the Windows taskbar" "$Dest\runtime\bin\kfenetre-ctl.exe" "restore"
# This entry kept no record of the taskbar state, so a crash left the taskbar on auto-hide: the session entry replaces it.
foreach ($old in "KFenetre (hide Explorer taskbar)", "KFenetre (companion mode, simple)", "KFenetre session (companion, watchdog)",
    "KFenetre session (hide Explorer taskbar, watchdog)", "Restore Explorer taskbar") {
    Remove-Item "$sm\$old.lnk" -ErrorAction SilentlyContinue
}
# first-run: Start Menu apps for the launcher, then default config once plasmashell has written its own
$sync = "$Dest\runtime\bin\kfenetre-appsync.exe"
if (Test-Path $sync) { & $sync } else { & powershell -NoProfile -ExecutionPolicy Bypass -File "$Dest\tools\gen-start-menu-apps.ps1" }  # PowerShell script = fallback
if ($StartAtSignIn) { Write-Host "Start at sign-in: $(& "$Dest\tools\autostart.ps1" -Action On)" }
Write-Host "Installed to $Dest."
Write-Host "Start a 'KFenetre' entry from the Start Menu. The icon theme is set at the first start; the desktop folder"
Write-Host "and pinned apps are set by themselves at the second start, and never replace your own settings."
Write-Host "Hidden Mode is reversible: press Ctrl+Alt+Shift+E (session mode) or use 'Restore the Windows taskbar' to bring the normal taskbar back."
