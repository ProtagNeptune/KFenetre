<#
 Stops every KFenetre program that runs from one installation and gives Explorer's taskbar back.
 Used by the installer (before an update), by the uninstaller and by install.ps1 / uninstall.ps1. Safe to run at any time.
   powershell -NoProfile -ExecutionPolicy Bypass -File stop-kfenetre.ps1 [-Dest <installation folder>]
 Only programs whose file is inside -Dest are stopped: other Plasma or KDE installations are left alone.
 Changes nothing else on the PC (no registry, no files outside %LOCALAPPDATA%\kfenetre).
#>
param([string]$Dest = (Split-Path -Parent $PSScriptRoot))
$ErrorActionPreference = "SilentlyContinue"
$Dest = $Dest.TrimEnd('\')
# Everything that runs from inside -Dest is stopped, so the folder must be a KFenetre installation (never C:\ or a home folder).
if (-not $Dest -or -not (Test-Path -LiteralPath (Join-Path $Dest "runtime\bin"))) {
    Write-Host "stop-kfenetre: '$Dest' is not a KFenetre installation (no runtime\bin). Nothing was stopped."
    return
}
$prefix = $Dest + '\'
$ctl = Join-Path $Dest "runtime\bin\kfenetre-ctl.exe"

# CIM gives the path of 64-bit programs to a 32-bit PowerShell too (an installer may start that one).
function Get-KFenetreProcess {
    Get-CimInstance Win32_Process | Where-Object {
        $_.ExecutablePath -and $_.ExecutablePath.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase) -and $_.ProcessId -ne $PID -and
            $_.Name -notlike 'unins*.exe'   # the uninstaller itself may be the one that runs this script
    }
}

# 1. Ask a running session to end by itself (it stops Plasma and restores the taskbar), then force the taskbar back.
if (Test-Path -LiteralPath $ctl) { & $ctl restore | Out-Null }

# 2. Stop what is left. The session watchdog goes first, so that it cannot start Plasma again.
Get-KFenetreProcess | Where-Object { $_.Name -eq 'kfenetre-session.exe' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
for ($i = 0; $i -lt 3; $i++) {
    $left = @(Get-KFenetreProcess)
    if (-not $left) { break }
    $left | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
    Start-Sleep -Milliseconds 500
}

# 3. A session that was stopped by force did not restore anything: put the taskbar back once more.
if (Test-Path -LiteralPath $ctl) { & $ctl restore | Out-Null }
if (-not (Get-Process explorer)) { Start-Process explorer }
