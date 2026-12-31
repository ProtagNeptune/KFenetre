<#
 Languages in the test VM: shows what KFenetre will use, starts one language after another if asked, and says what to look at.
   powershell -NoProfile -ExecutionPolicy Bypass -File tests\win\test-languages.ps1                   only the list (starts nothing)
   powershell ... -File tests\win\test-languages.ps1 -Start -Languages de,ar,ja [-App dolphin.exe]    one after another
   powershell ... -File tests\win\test-languages.ps1 -Mapping                                         only the test of language.cmd
 -Install    installation folder (default: %LOCALAPPDATA%\Programs\KFenetre)
 -App        the program to start with tools\run-kapp.cmd, for example systemsettings.exe. Without it: Plasma itself
 It sets LANGUAGE and LANG only for the programs it starts. It changes no settings of Windows or Plasma.
 Before Plasma starts, end a running KFenetre with "Restore the Windows taskbar". This script stops no program that it did not start.
#>
param([string[]]$Languages, [switch]$Start, [switch]$Mapping, [string]$App,
    [string]$Install = (Join-Path $env:LOCALAPPDATA "Programs\KFenetre"))
$ErrorActionPreference = "Stop"
# powershell -File passes "de,ar" as one text
$Languages = @($Languages | ForEach-Object { $_ -split ',' } | Where-Object { $_ })

$tools = Join-Path $Install "tools"
if (-not (Test-Path -LiteralPath "$tools\language.cmd")) { $tools = Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) "tools" }

# KDE language -> LANG and what is special about it
$plan = [ordered]@{
    "fr"          = @("fr_FR", "reference: everything in French")
    "de"          = @("de_DE", "long words: power modes in the battery popup, buttons, settings pages")
    "fi"          = @("fi_FI", "long words: same places as German")
    "ru"          = @("ru_RU", "Cyrillic, long words: power modes, tooltips")
    "ar"          = @("ar_SA", "right to left: launcher at the right end of the panel, clock at the left, popups mirrored")
    "he"          = @("he_IL", "right to left: same as Arabic; English names inside Hebrew text stay readable")
    "ug"          = @("ug_CN", "right to left script, but Qt has no Uyghur: the layout stays left to right (known)")
    "ja"          = @("ja_JP", "Japanese shapes of the characters, no empty boxes; KDE itself is 92 % translated")
    "ko"          = @("ko_KR", "no empty boxes; lines break between words")
    "zh_CN"       = @("zh_CN", "names of apps, widgets and settings pages too, not only menus")
    "zh_TW"       = @("zh_TW", "Traditional characters, names of widgets and settings pages too")
    "hi"          = @("hi_IN", "joined letters; about half of KDE is in English (KDE's own state)")
    "ta"          = @("ta_IN", "joined letters, long words")
    "sr@latin:sr" = @("sr_RS", "Latin letters; app names from .desktop files may be Cyrillic (known)")
    "ca@valencia:ca" = @("ca_ES", "Valencian forms")
    "pt"          = @("pt_PT", "'ficheiros', not 'arquivos'")
    "pt_BR"       = @("pt_BR", "'arquivos', not 'ficheiros'")
    "en_GB"       = @("en_GB", "'colour', not 'color'")
}
$look = @(
    "launcher: Favorites, All Applications, Places, the search field, Restart and Shut Down",
    "right-click on the panel, the desktop and the clock; the calendar with day and month names",
    "Add Widgets: names and descriptions of our five widgets and of KDE's",
    "volume, battery, network, Bluetooth and brightness: tooltip, popup and menu; is any text cut off or on top of another?",
    "a notification, the clipboard list",
    "System Settings: page names at the left, and the search",
    "Dolphin: menus, Places, the date of a file, the delete question (Yes/No buttons are Qt's own texts)"
)

# --- language.cmd: Windows name -> LANGUAGE. Starts nothing but cmd.exe. ---
function Test-Mapping {
    $expected = [ordered]@{
        "zh-Hans-CN" = "zh_CN"; "zh-Hans-SG" = "zh_CN"; "zh-Hant-TW" = "zh_TW"; "zh-Hant-HK" = "zh_TW"; "zh-HK" = "zh_TW"; "zh-MO" = "zh_TW"
        "sr-Latn-RS" = "sr@latin:sr"; "sr-Cyrl-RS" = ""; "sr-Cyrl-BA" = "sr@ijekavian:sr"; "sr-Latn-BA" = "sr@ijekavianlatin:sr@latin:sr"
        "ca-ES-valencia" = "ca@valencia:ca"; "ca-ES" = ""; "uz-Cyrl-UZ" = "uz@cyrillic:uz"; "uz-Latn-UZ" = ""
        "nb-NO" = ""; "nn-NO" = ""; "pt-PT" = ""; "pt-BR" = ""; "en-GB" = ""; "he-IL" = ""; "id-ID" = ""; "de-DE" = ""; "az-Latn-AZ" = ""
    }
    $failed = 0
    $saved = $env:LANGUAGE
    $script = Join-Path ([IO.Path]::GetTempPath()) ("kfenetre-lang-" + [Guid]::NewGuid().ToString("N") + ".cmd")
    Set-Content -LiteralPath $script -Encoding ASCII -Value @("@echo off", "call ""$tools\language.cmd"" %1", "echo LANGUAGE=[%LANGUAGE%]")
    try {
        $env:LANGUAGE = $null
        foreach ($name in $expected.Keys) {
            $got = [string](& cmd.exe /d /c $script $name | Select-Object -Last 1)
            if ($got -ne "LANGUAGE=[$($expected[$name])]") { $failed++; Write-Host "FAILED: $name gives $got, expected [$($expected[$name])]" }
        }
    } finally { $env:LANGUAGE = $saved; Remove-Item -LiteralPath $script }
    Write-Host "language.cmd: $($expected.Count - $failed) of $($expected.Count) Windows languages as expected"
    return $failed
}

if ($Mapping) { exit [int]((Test-Mapping) -gt 0) }

if (-not $Languages) { $Languages = @($plan.Keys) }
$locale = Join-Path $Install "runtime\bin\data\locale"
Write-Host "What to look at in every language:"
$look | ForEach-Object { Write-Host "  [ ] $_" }
Write-Host ""
foreach ($l in $Languages) {
    $key = @($plan.Keys | Where-Object { $_ -eq $l -or ($_ -split ':')[0] -eq $l })[0]
    $lang = $(if ($key) { $plan[$key][0] } else { "" })
    $note = $(if ($key) { $plan[$key][1] } else { "no notes" })
    $value = $(if ($key) { $key } else { $l })
    $folder = Join-Path $locale (($value -split ':')[0])
    $count = $(if (Test-Path -LiteralPath $folder) { @(Get-ChildItem -LiteralPath $folder -Recurse -Filter *.mo).Count } else { 0 })
    Write-Host ("{0,-16} LANG={1,-6} {2,4} catalogs  {3}" -f $value, $lang, $count, $note)
    if (-not $Start) { continue }

    if (-not $App -and (Get-Process plasmashell -ErrorAction SilentlyContinue)) {
        Write-Host "Plasma is running. End it first (Start Menu: Restore the Windows taskbar), then run this again."
        exit 1
    }
    $saved = @{ LANGUAGE = $env:LANGUAGE; LANG = $env:LANG }
    try {
        # Without this, a launcher that was itself started from Plasma would drop the two values
        $env:KFENETRE_LANGUAGE_SET = $null
        $env:KFENETRE_LANG_SET = $null
        $env:LANGUAGE = $value
        if ($lang) { $env:LANG = $lang -replace "_", "-" }  # Qt on Windows wants de-DE, as in plasma-localerc
        $launcher = $(if ($App) { "/c """"$Install\tools\run-kapp.cmd"" $App""" } else { "/c """"$Install\tools\launch-plasmashell.cmd""""" })
        $p = Start-Process cmd.exe -ArgumentList $launcher -WindowStyle Hidden -PassThru
    } finally { $env:LANGUAGE = $saved.LANGUAGE; $env:LANG = $saved.LANG }
    if ($App) {
        Write-Host "  Look at $App, then close it to go on."
        $p.WaitForExit()
    } else {
        Write-Host "  Look at Plasma. To go on, run this in another window: kfenetre-ctl restore"
        $p.WaitForExit()
        Start-Sleep -Seconds 3
    }
}
if (-not $Start) { Write-Host "`nNothing was started. Add -Start to go through these languages, and -App dolphin.exe or systemsettings.exe for one program." }
