# Checks "tools\first-run-config.ps1 -Auto" against a scratch folder that stands in for %LOCALAPPDATA%.
# Changes nothing on the PC: no registry, no real settings, and the scratch folder is removed at the end.
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\win\test-first-run-auto.ps1
$ErrorActionPreference = "Stop"
$script = Join-Path $PSScriptRoot "..\..\tools\first-run-config.ps1"
$tmp = Join-Path ([IO.Path]::GetTempPath()) ("kfenetre-test-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory $tmp | Out-Null
$saved = $env:LOCALAPPDATA
$failed = 0
function Check($cond, $what) { if (-not $cond) { Write-Host "FAILED: $what"; $script:failed++ } }
$applets = "$tmp\plasma-org.kde.plasma.desktop-appletsrc"
$marker = "$tmp\kfenetre\first-run-done"
try {
    if (Get-Process plasmashell -ErrorAction SilentlyContinue) { Write-Host "SKIPPED: Plasma is running"; exit 0 }
    $env:LOCALAPPDATA = $tmp

    # 1. Very first start: Plasma has not made a layout yet.
    & $script -Auto *> $null
    Check ((Get-Content "$tmp\kdeglobals") -contains "Theme=breeze") "the icon theme is set at the first start"
    Check (-not (Test-Path $marker)) "no marker before a layout exists"

    # 2. Second start: there is a layout, and the user has picked another icon theme in the meantime.
    Set-Content "$tmp\kdeglobals" @("[Icons]", "Theme=oxygen")
    Set-Content $applets @("[Containments][1]", "plugin=org.kde.plasma.folder", "", "[Containments][2][Applets][5]", "plugin=org.kde.plasma.icontasks")
    & $script -Auto *> $null
    $a = Get-Content $applets
    Check ((Get-Content "$tmp\kdeglobals") -contains "Theme=oxygen") "the user's icon theme is kept"
    Check (-not ((Get-Content "$tmp\kdeglobals") -contains "Theme=breeze")) "no second Theme key is added"
    Check (@($a -like "url=desktop:/").Count -eq 1) "the desktop folder is set"
    Check (@($a -like "launchers=*org.kde.dolphin.desktop*").Count -eq 1) "Dolphin is pinned"
    Check (Test-Path $marker) "the marker is written once everything is done"
    Check (Test-Path "$tmp\kfenetre\first-run-backup\plasma-org.kde.plasma.desktop-appletsrc") "the files are copied before the first change"
    Check (-not (Get-ChildItem $tmp -Filter "kfenetre-config-backup-*")) "-Auto makes no dated backup folders"

    # 3. With the marker, nothing is touched again.
    Set-Content $applets @("[Containments][1]", "plugin=org.kde.plasma.folder")
    & $script -Auto *> $null
    Check (@(Get-Content $applets).Count -eq 2) "nothing is changed once the marker exists"

    # 4. Even without the marker, choices of the user stay: an emptied list of pinned apps, another desktop folder.
    Remove-Item $marker
    Set-Content $applets @("[Containments][1]", "plugin=org.kde.plasma.folder", "", "[Containments][1][General]", "url=file:///D:/Stuff", "",
        "[Containments][2][Applets][5]", "plugin=org.kde.plasma.icontasks", "", "[Containments][2][Applets][5][Configuration][General]", "launchers=")
    & $script -Auto *> $null
    $a = Get-Content $applets
    Check ($a -contains "launchers=") "an emptied list of pinned apps stays empty"
    Check ($a -contains "url=file:///D:/Stuff") "the user's desktop folder is kept"
    Check (@($a -like "launchers=*").Count -eq 1 -and @($a -like "url=*").Count -eq 1) "no key is added twice"

    # 5. By hand (without -Auto) the script still sets its values, as before.
    & $script *> $null
    Check ((Get-Content $applets) -like "launchers=*org.kde.dolphin.desktop*") "without -Auto the pinned apps are set again"
} finally {
    $env:LOCALAPPDATA = $saved
    Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
}
if ($failed) { Write-Host "$failed check(s) failed"; exit 1 }
Write-Host "first-run -Auto: all checks passed"
