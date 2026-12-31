<#
 Checks the translations of a package or a Craft tree: is every catalog there, readable, and how much of it is translated?
   powershell -NoProfile -ExecutionPolicy Bypass -File tools\check-translations.ps1 -Root C:\CraftRoot
   powershell ... -File tools\check-translations.ps1 -Root dist\KFenetre-0.1.0\runtime [-All] [-Strict]
 -Root    the folder that contains bin\data\locale and translations
 -All     one line per language, not only the summary
 -Strict  exit code 1 if something is missing or damaged (default: warnings only)
 Nothing is changed. Called by tools\package.ps1.
 The numbers in $catalogs were counted in the official source packages (Plasma 6.8.4, Frameworks 6.33.0, Dolphin 26.12.0) on
 2026-12-31: how many languages have the catalog, and how many texts it has. Count them again after an update of KDE.
#>
param([Parameter(Mandatory = $true)][string]$Root, [switch]$All, [switch]$Strict)
$ErrorActionPreference = "Stop"
$locale = Join-Path $Root "bin\data\locale"
$catalogs = [ordered]@{
    "libplasma6"                                 = @(63, 58)
    "plasmashell"                                = @(66, 71)
    "plasma_applet_org.kde.plasma.kickoff"       = @(63, 64)
    "libkicker"                                  = @(64, 59)
    "plasma_applet_org.kde.plasma.notifications" = @(71, 78)
    "plasma_applet_org.kde.plasma.clipboard"     = @(62, 5)
    "systemsettings"                             = @(87, 38)
    "kio6"                                       = @(95, 1188)
    "dolphin"                                    = @(91, 1022)
}
# Languages of qtbase in Qt 6.12. Plasma's own texts do not need them, only Qt's dialogs do.
$qt = "ar bg ca cs da de es fa fi fr gd he hr hu it ja ka kk ko lg lv nl nn pl pt_BR ru sk sv tr uk zh_CN zh_TW" -split " "
$problems = New-Object System.Collections.Generic.List[string]

# Number of translated texts of a .mo file (GNU gettext, little-endian), or -1 if it is damaged
function Read-Mo([string]$path) {
    try {
        $b = [IO.File]::ReadAllBytes($path)
        if ($b.Length -lt 28 -or [BitConverter]::ToUInt32($b, 0) -ne 2500072158) { return -1 }
        $count = [BitConverter]::ToInt32($b, 8); $texts = [BitConverter]::ToInt32($b, 12); $strings = [BitConverter]::ToInt32($b, 16)
        if ($count -lt 1 -or $texts + 8 * $count -gt $b.Length -or $strings + 8 * $count -gt $b.Length) { return -1 }
        # The last string must end inside the file
        $last = $strings + 8 * ($count - 1)
        if ([BitConverter]::ToInt32($b, $last) + [BitConverter]::ToInt32($b, $last + 4) -ge $b.Length) { return -1 }
        # The first text is empty: its translation is the header
        if ([BitConverter]::ToInt32($b, $texts) -ne 0) { return -1 }
        $header = [Text.Encoding]::UTF8.GetString($b, [BitConverter]::ToInt32($b, $strings + 4), [BitConverter]::ToInt32($b, $strings))
        if ($header -notmatch '(?i)charset=utf-8') { return -1 }
        return $count - 1
    } catch { return -1 }
}

if (-not (Test-Path -LiteralPath $locale)) {
    $problems.Add("no translations at all: $locale does not exist")
    $languages = @()
} else {
    $languages = @(Get-ChildItem -LiteralPath $locale -Directory | ForEach-Object Name | Where-Object { $_ -notmatch '^en(_US)?$' } | Sort-Object)
}
$have = @{}; $done = @{}
foreach ($c in $catalogs.Keys) { $have[$c] = 0 }
foreach ($l in $languages) {
    $done[$l] = 0
    foreach ($c in $catalogs.Keys) {
        $f = "$locale\$l\LC_MESSAGES\$c.mo"
        if (-not (Test-Path -LiteralPath $f)) { continue }
        $n = Read-Mo $f
        if ($n -lt 0) { $problems.Add("damaged: $l\$c.mo"); continue }
        $have[$c]++
        $done[$l] += $n
    }
}
foreach ($c in $catalogs.Keys) {
    if ($have[$c] -lt $catalogs[$c][0]) { $problems.Add("$c.mo: $($have[$c]) of $($catalogs[$c][0]) languages") }
}

# Our own texts: every language that has a .po file in the repository
$po = Join-Path (Split-Path $PSScriptRoot -Parent) "po"
$ours = @{}
if (Test-Path -LiteralPath $po) {
    foreach ($d in Get-ChildItem -LiteralPath $po -Directory) {
        $n = Read-Mo "$locale\$($d.Name)\LC_MESSAGES\kfenetre.mo"
        if ($n -lt 0) { $problems.Add("missing or damaged: $($d.Name)\kfenetre.mo") } else { $ours[$d.Name] = $n }
    }
}

# Qt: a .qm file starts with a fixed number. qt_xx.qm only lists the others.
foreach ($l in $qt) {
    $f = "$Root\translations\qtbase_$l.qm"
    if (-not (Test-Path -LiteralPath $f)) { $problems.Add("missing: translations\qtbase_$l.qm"); continue }
    $b = New-Object byte[] 4
    $s = [IO.File]::OpenRead($f); try { [void]$s.Read($b, 0, 4) } finally { $s.Dispose() }
    if ([BitConverter]::ToString($b) -ne "3C-B8-64-18") { $problems.Add("damaged: translations\qtbase_$l.qm") }
}

# How much is translated. Below 100 % although every file is there: KDE's translators have not done the rest.
$total = 0; foreach ($c in $catalogs.Keys) { $total += $catalogs[$c][1] }
$max = 0; foreach ($n in $ours.Values) { if ($n -gt $max) { $max = $n } }
$rows = foreach ($l in $languages) {
    $percent = [int][Math]::Floor(100 * $done[$l] / $total)
    [pscustomobject]@{
        Language = $l
        KDE      = $percent
        KFenetre = $(if ($max -and $ours.ContainsKey($l)) { [int][Math]::Floor(100 * $ours[$l] / $max) } else { 0 })
        Qt       = $(if ($qt -contains $l -or $qt -contains ($l -replace '[_@].*$')) { "yes" } else { "-" })
        State    = $(if ($percent -ge 95) { "complete" } elseif ($percent -ge 50) { "partly" } else { "mostly English" })
    }
}
$rows = @($rows)
if ($All) { $rows | Sort-Object @{ e = "KDE"; Descending = $true }, Language | Format-Table -AutoSize | Out-String | Write-Host }
Write-Host "Translations: $($languages.Count) languages (share of KDE's main texts that is translated)"
foreach ($s in "complete", "partly", "mostly English") {
    $names = @($rows | Where-Object State -eq $s | ForEach-Object { if ($s -eq "complete") { $_.Language } else { "$($_.Language) $($_.KDE)%" } })
    Write-Host ("  {0,-15}{1,3}  {2}" -f $s, $names.Count, ($names -join " "))
}
Write-Host "  KFenetre's own texts complete in $(@($ours.Values | Where-Object { $_ -eq $max }).Count) languages, Qt's dialogs in $($qt.Count)"
if ($problems.Count) {
    # One warning only: GitHub shows at most ten per step
    Write-Host "::warning::translations: $($problems.Count) problems, the first ones: $((@($problems) | Select-Object -First 8) -join '; ')"
    $problems | ForEach-Object { Write-Host "  $_" }
    if ($Strict) { exit 1 }
}
