<#
 KFenetre first-run configuration for the Windows Plasma shell (idempotent; backs up what it changes).
 Writes into %LOCALAPPDATA%: kdeglobals (icon theme), plasma-org.kde.plasma.desktop-appletsrc (wallpaper, desktop folder).
 Run with plasmashell stopped. Global shortcuts need no setup: kfenetre-globalaccel activates them.
 -Auto: what launch-plasmashell.cmd runs before each start, until it has run once with a Plasma layout present (normally
 the second start). It only adds settings that are not there yet, so it never replaces a choice
 of the user, and it leaves %LOCALAPPDATA%\kfenetre\first-run-done behind so that it does not run again.
#>
# Without -Wallpaper, the desktop shows the wallpaper of Windows.
param([string]$Wallpaper = "", [switch]$Auto)
$ErrorActionPreference = "Stop"
$dir = $env:LOCALAPPDATA
$marker = Join-Path $dir "kfenetre\first-run-done"
if ($Auto -and ((Test-Path $marker) -or (Get-Process plasmashell -ErrorAction SilentlyContinue))) { exit 0 }
$bak = Join-Path $dir ("kfenetre-config-backup-" + (Get-Date -Format yyyyMMdd-HHmmss))
if ($Auto) { $bak = Join-Path $dir "kfenetre\first-run-backup" }   # one copy, of the files as they were before the first change
$existing = @("kdeglobals","plasma-org.kde.plasma.desktop-appletsrc" | Where-Object { Test-Path "$dir\$_" })
if ($existing -and -not ($Auto -and (Test-Path $bak))) {
    New-Item -ItemType Directory -Force $bak | Out-Null
    foreach ($f in $existing) { Copy-Item "$dir\$f" $bak }
}

# True if the key is already in the file, whatever its value (KConfig may add a suffix such as [$i] to the key).
function Test-IniKey([string]$Path, [string]$Section, [string]$Key) {
    if (-not (Test-Path $Path)) { return $false }
    $in = $false
    foreach ($l in [System.IO.File]::ReadAllLines($Path)) {
        if ($l -match '^\[(.+)\]\s*$') { $in = ($Matches[1] -eq $Section) }
        elseif ($in -and $l -match ("^" + [regex]::Escape($Key) + "(\[[^\]]*\])?=")) { return $true }
    }
    return $false
}

function Set-IniValue([string]$Path, [string]$Section, [string]$Key, [string]$Value) {
    if ($Auto -and (Test-IniKey $Path $Section $Key)) { return }   # -Auto never replaces a value that is already there
    $lines = @(); if (Test-Path $Path) { $lines = [System.IO.File]::ReadAllLines($Path) }
    $out = New-Object System.Collections.Generic.List[string]
    $in = $false; $done = $false; $seen = $false
    foreach ($l in $lines) {
        if ($l -match '^\[(.+)\]\s*$') {
            if ($in -and -not $done) { $out.Add("$Key=$Value"); $done = $true }
            $in = ($Matches[1] -eq $Section); if ($in) { $seen = $true }
        } elseif ($in -and $l -match ("^" + [regex]::Escape($Key) + "=")) { $out.Add("$Key=$Value"); $done = $true; continue }
        $out.Add($l)
    }
    if ($in -and -not $done) { $out.Add("$Key=$Value"); $done = $true }
    if (-not $seen) { if ($out.Count) { $out.Add("") }; $out.Add("[$Section]"); $out.Add("$Key=$Value") }
    [System.IO.File]::WriteAllLines($Path, $out)
}

# icon theme (no KDE platform theme plugin on Windows)
Set-IniValue "$dir\kdeglobals" "Icons" "Theme" "breeze"

# wallpaper + desktop folder on the first folder-view containment (needs a generated layout, i.e. plasmashell ran once)
$applets = "$dir\plasma-org.kde.plasma.desktop-appletsrc"
if (Test-Path $applets) {
    $id = ([System.IO.File]::ReadAllLines($applets) | Select-String -Pattern '^\[Containments\]\[(\d+)\]$' | ForEach-Object { $_.Matches[0].Groups[1].Value } | Select-Object -First 1)
    if ($Wallpaper) {
        Set-IniValue $applets "Containments][$id" "wallpaperplugin" "org.kde.image"
        Set-IniValue $applets "Containments][$id][Wallpaper][org.kde.image][General" "Image" "file:///$($Wallpaper -replace '\\','/')"
    }
    # The default of Plasma: the desktop of the user, wherever it is, and the one all users share.
    # Earlier versions of this script wrote a fixed path here, which is wrong when OneDrive holds the desktop.
    Set-IniValue $applets "Containments][$id][General" "url" "desktop:/"
    $craftRoot = if ($env:CRAFTROOT) { $env:CRAFTROOT } elseif (Test-Path "$PSScriptRoot\..\runtime\bin") { (Resolve-Path "$PSScriptRoot\..\runtime").Path } else { "C:\CraftRoot" }
    $craftApps = ($craftRoot -replace '\\','/') + "/bin/data/applications"
    # pin Dolphin and System Settings (Craft-built) in the task manager
    $lines = [System.IO.File]::ReadAllLines($applets); $cur = $null; $tm = $null
    foreach ($l in $lines) {
        if ($l -match '^\[(Containments\]\[\d+\]\[Applets\]\[\d+)\]$') { $cur = $Matches[1] }
        elseif ($l -eq 'plugin=org.kde.plasma.icontasks' -and $cur) { $tm = $cur; break }
    }
    if ($tm) {
        $launchers = "file:///$craftApps/org.kde.dolphin.desktop,file:///$craftApps/systemsettings.desktop"
        # Keep the app store that the default panel pinned (UniGetUI or the Microsoft Store), but not if the user unpinned it.
        $current = @($lines | Where-Object { $_ -like 'launchers=*' })
        $wanted = -not $current -or ($current -match 'kfenetre-appstore\.desktop')
        if ($wanted -and (Test-Path "$dir\applications\kfenetre-appstore.desktop")) { $launchers += ",applications:kfenetre-appstore.desktop" }
        Set-IniValue $applets "$tm][Configuration][General" "launchers" $launchers
    }
} else { Write-Warning "No Plasma layout yet: start plasmashell once, stop it, then re-run for wallpaper/desktop folder." }

# -Auto: no marker without a layout, so that a later start finishes the work.
if ($Auto -and -not (Test-Path $applets)) { exit 0 }

if ($Auto) { New-Item -ItemType File -Force $marker | Out-Null }
Write-Host "KFenetre first-run config applied. Backup: $bak"
