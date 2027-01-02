<#
 Build the KFenetre runtime from scratch with Craft and produce the packages (used by .github/workflows/package.yml,
 runnable locally on a clean machine too).  UNTESTED end to end on a fresh runner: expect to iterate on the first CI runs.
   powershell -File tools\ci-build.ps1 [-CraftRoot C:\CraftRoot] [-Version 0.1.0] [-Abi windows-cl-msvc2022-x86_64]
#>
param(
    [string]$CraftRoot = "C:\CraftRoot",
    [string]$Version = "0.1.0",
    [string]$Abi = "windows-cl-msvc2026-x86_64",
    [string]$PlasmaTarget = "6.8.4",
    [string]$FrameworksTarget = "6.33.0",
    # "fail" stops the build when a shipped file or component has no known license, "warn" only lists it
    [ValidateSet("off", "warn", "fail")][string]$LicenseCheck = "warn",
    # A package to publish: collect all license texts, however long the downloads take
    [switch]$Release,
    # Folder that keeps the built FFmpeg for the next build
    [string]$FFmpegCache = ""
)
$ErrorActionPreference = "Stop"
$repo = Split-Path $PSScriptRoot -Parent
$env:KF_IGNORE_PLATFORM_CHECK = "ON"
$env:KFENETRE_VERSION = $Version   # for the version in our programs, see cmake\KFenetreIcon.cmake

$script:tail = New-Object System.Collections.Generic.Queue[string]
function Capture { process { $l = "$_"; Write-Host $l; $script:tail.Enqueue($l); if ($script:tail.Count -gt 25) { [void]$script:tail.Dequeue() } } }
function Step($msg) { $script:tail.Clear(); Write-Host "::group::$msg" }
function EndStep() { Write-Host "::endgroup::" }

try {
# ---- 1. Craft ------------------------------------------------------------------------------------------------------
if (-not (Test-Path "$CraftRoot\craft\craftenv.ps1")) {
    Step "Bootstrap Craft"
    $boot = Join-Path $env:TEMP "CraftBootstrap.py"
    Invoke-WebRequest "https://raw.githubusercontent.com/KDE/craft/master/setup/CraftBootstrap.py" -OutFile $boot
    # The bootstrap defaults to msvc2022 (+ MinSizeRel), for which KDE publishes no binary cache; select msvc2026 /
    # RelWithDebInfo *before* its own first `craft` call (the ABI cannot be changed afterwards without redoing it).
    $src = Get-Content $boot -Raw
    $src = $src -replace '(?m)^(\s*)\("msvc2022", "cl"\),\s*$', '$1("msvc2026", "cl"),'
    $src = $src -replace '(?m)^(\s*)boot\.setSettingsValue\("ShortPath"', ('$1boot.setSettingsValue("Compile", "BuildType", "RelWithDebInfo")' + "`n" + '$1boot.setSettingsValue("ShortPath"')
    if ($src -notmatch 'msvc2026", "cl"\),\s*\n\s*returnDefaultWithoutPrompt') { throw "CraftBootstrap.py layout changed: cannot select msvc2026" }
    Set-Content $boot $src -NoNewline
    python $boot --prefix $CraftRoot --use-defaults 2>&1 | Capture
    if ($LASTEXITCODE) { throw "Craft bootstrap failed" }
    EndStep
}
$settings = "$CraftRoot\etc\CraftSettings.ini"
(Get-Content $settings) -replace '^#?\s*ABI\s*=.*', "ABI = $Abi" | Set-Content $settings
# KDE's binary cache only exists for msvc2026 + RelWithDebInfo/Release (not msvc2022 / MinSizeRel)
(Get-Content $settings) -replace '^#?\s*BuildType\s*=.*', 'BuildType = RelWithDebInfo' | Set-Content $settings
# craftenv.ps1 starts with `cls`, which throws "The handle is invalid" without a console (CI)
Set-Alias -Name cls -Value Out-Null -Force -Option AllScope -Scope Global
$sccache = (Get-Command sccache -ErrorAction SilentlyContinue).Source
. "$CraftRoot\craft\craftenv.ps1" *> $null

# Only compile the files that changed. sccache compares the code, the options and the compiler of each file.
if ($sccache) {
    $env:KFENETRE_SCCACHE = $sccache
    $env:SCCACHE_IGNORE_SERVER_IO_ERROR = "1" # then just compile the file
    $env:SCCACHE_IDLE_TIMEOUT = "0"           # the statistics at the end cover the whole build
    $env:CMAKE_TOOLCHAIN_FILE = "$repo\tools\ci-toolchain.cmake"
    Write-Host "compiler cache: $sccache"
}

# While KDE rebuilds its binary cache, its list of packages is missing or incomplete. Fill the gaps with the packages that the
# last successful build left in the download cache
Step "Saved packages"
python "$repo\tools\saved-packages.py" $CraftRoot 2>&1 | Capture
if ($LASTEXITCODE) { throw "saved-packages.py failed" }
EndStep

# No unit tests for KDE packages: they only add build time and some need Qt modules the cache lacks (e.g. krunner autotests)
$bs = "$CraftRoot\etc\BlueprintSettings.ini"
if (-not (Select-String -Path $bs -Pattern '^\[kde\]\s*$' -Quiet)) { Add-Content $bs "`n[kde]`nbuildTests = False`n" }

function Invoke-Craft {
    craft --ci-mode @args 2>&1 | Capture
    if ($LASTEXITCODE) { throw "craft $($args -join ' ') failed ($LASTEXITCODE)" }
}

# ---- 2. blueprint overlays ------------------------------------------------------------------------------------------
Step "Blueprint overlays"
$bp = "$CraftRoot\etc\blueprints\locations\craft-blueprints-kde"
Copy-Item -Recurse -Force "$repo\craft\blueprints\kde\*" "$bp\kde"
# small edits to upstream blueprints (Windows platform flags, dropped kwin/kauth deps, KUserFeedback off, no nonfree FFmpeg)
git -C $bp apply --whitespace=nowarn "$repo\craft\blueprints\blueprint-edits.patch"
if ($LASTEXITCODE) { throw "blueprint-edits.patch does not apply to the current blueprints" }
# Craft can lag behind a Plasma point release: register $PlasmaTarget and make it the default, so that the Plasma
# packages built without --target (plasma-activities, knighttime, systemsettings ...) use the same version
$plasmaIni = "$bp\kde\plasma\version.ini"
$ini = Get-Content $plasmaIni | ForEach-Object {
    if ($_ -match '^tarballs\s*=\s*(.*)$') {
        $versions = @($Matches[1] -split ';' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
        if ($versions -notcontains $PlasmaTarget) { $versions += $PlasmaTarget }
        "tarballs = $($versions -join ';')"
    } elseif ($_ -match '^defaulttarget\s*=') { "defaulttarget = $PlasmaTarget" }
    else { $_ }
}
if ($ini -notcontains "defaulttarget = $PlasmaTarget" -or -not ($ini -match '^tarballs = ')) { throw "version.ini layout changed: cannot select Plasma $PlasmaTarget" }
Set-Content $plasmaIni $ini
# The patched Frameworks must have Craft's default version, otherwise Craft replaces them with its unpatched binaries
$kfDefault = (Select-String -Path "$bp\kde\frameworks\version.ini" -Pattern '^defaulttarget\s*=\s*(\S+)').Matches[0].Groups[1].Value
if ($kfDefault -ne $FrameworksTarget) { throw "Craft now defaults to KDE Frameworks $kfDefault, not $FrameworksTarget`: update FrameworksTarget and the Frameworks patches" }
# reconstructed KStatusNotifierItem D-Bus interface XMLs (not in the Windows cache)
New-Item -ItemType Directory -Force "$CraftRoot\bin\data\dbus-1\interfaces" | Out-Null
Copy-Item -Force "$repo\craft\overlay-files\dbus-interfaces\*.xml" "$CraftRoot\bin\data\dbus-1\interfaces\"
EndStep

# ---- 3. packages from cache (everything that needs no patch) ---------------------------------------------------------
# ---- 3. patched packages, in dependency order (kcoreaddons/kconfig/kglobalaccel first: nothing may pull them in unpatched) ------------------------------------------------------------------------
$patch = "C:\Program Files\Git\usr\bin\patch.exe"
$builds = @(
    @{ pkg = "kcoreaddons";             target = $FrameworksTarget; patches = @("0109") },
    @{ pkg = "kconfig";                 target = $FrameworksTarget; patches = @("0010", "0064", "0081", "0101") },
    @{ pkg = "kglobalaccel";            target = $FrameworksTarget; patches = @("0001") },
    @{ pkg = "kstatusnotifieritem";     target = $FrameworksTarget; patches = @("0012") },
    @{ pkg = "kiconthemes";             target = $FrameworksTarget; patches = @("0076") },
    @{ pkg = "kpackage";                target = $FrameworksTarget; patches = @("0077") },
    @{ pkg = "sonnet";                  target = $FrameworksTarget; patches = @("0085") },
    @{ pkg = "libplasma";               target = $PlasmaTarget;     patches = @("0002", "0009", "0020", "0028", "0057", "0063", "0074", "0102") },
    @{ pkg = "kwindowsystem";           target = $FrameworksTarget; patches = @("0019", "0056", "0069") },
    @{ pkg = "knotifications";          target = $FrameworksTarget; patches = @("0027", "0049") },
    @{ pkg = "kio";                     target = $FrameworksTarget; patches = @("0041", "0088", "0097", "0106", "0108", "0111", "0116") },
    @{ pkg = "krunner";                 target = $FrameworksTarget; patches = @("0014") },
    @{ pkg = "plasma-activities-stats"; target = $PlasmaTarget;     patches = @("0004") },
    @{ pkg = "plasma5support";          target = $PlasmaTarget;     patches = @("0005") },
    @{ pkg = "kactivitymanagerd";       target = $PlasmaTarget;     patches = @("0006") },
    @{ pkg = "kglobalacceld";           target = $PlasmaTarget;     patches = @("0008", "0045", "0087") },
    @{ pkg = "plasma-workspace";        target = $PlasmaTarget;     patches = @("0003", "0011", "0013", "0015", "0016", "0018", "0023", "0024", "0025", "0026", "0029", "0031", "0032", "0034", "0035", "0043", "0046", "0047", "0048", "0053", "0054", "0059", "0060", "0061", "0062", "0065", "0066", "0067", "0068", "0070", "0072", "0073", "0075", "0078", "0079", "0080", "0082", "0083", "0084", "0086", "0089", "0091", "0092", "0093", "0094", "0095", "0096", "0098", "0099", "0100", "0103", "0104", "0105", "0107", "0112", "0113", "0114", "0115"); platformTheme = $true; coreHeaders = @("sessionconfig_win.h", "themepolicy.h", "accountsclient_win.h", "calculator.h") },
    @{ pkg = "plasma-desktop";          target = $PlasmaTarget;     patches = @("0007", "0017", "0022", "0030", "0037", "0042", "0055") }
)
# A build stops at its first error, and each CI attempt takes over an hour. After a failure, compile everything that still
# can be compiled and list all errors, so that they can be fixed together.
function Show-AllErrors($pkg) {
    $ninja = Get-ChildItem "$CraftRoot\build" -Recurse -Directory -Depth 5 -Filter $pkg |
        ForEach-Object { Get-ChildItem "$($_.FullName)\work" -Recurse -Depth 1 -Filter "build.ninja" -ErrorAction SilentlyContinue } | Select-Object -First 1
    if (-not $ninja) { Write-Host "no build.ninja for ${pkg}: it failed before compiling"; return }
    Write-Host "::endgroup::"
    Write-Host "::group::All errors in $pkg"
    $errors = @(ninja -C $ninja.DirectoryName -k 0 2>&1 | ForEach-Object { "$_" } | Where-Object { $_ -match '(error|fatal error) [A-Z]+\d+|: error|^FAILED|unresolved external' } | Select-Object -Unique)
    $errors | ForEach-Object { Write-Host $_ }
    if ($env:GITHUB_STEP_SUMMARY) { (@("## Errors in $pkg", '```') + ($errors | Select-Object -First 200) + '```') | Out-File -Append $env:GITHUB_STEP_SUMMARY }
}
function Build-Patched($b) {
    Step "Build $($b.pkg) $($b.target)"
    # dependencies first (from the cache, or from source for the patched packages built earlier in this list)
    Invoke-Craft --install-deps --target $b.target $b.pkg
    Invoke-Craft --no-cache --target $b.target --fetch --unpack $b.pkg
    $work = Get-ChildItem "$CraftRoot\build" -Recurse -Directory -Depth 5 -Filter $b.pkg |
        ForEach-Object { Get-ChildItem "$($_.FullName)\work" -Directory -Filter "$($b.pkg)-*" -ErrorAction SilentlyContinue } | Select-Object -First 1
    if (-not $work) { throw "work tree for $($b.pkg) not found" }
    if ($b.platformTheme) { Copy-Item "$repo\src\platformtheme\kfenetreplatformtheme.h" "$($work.FullName)\" }
    if ($b.coreHeaders) {
        New-Item -ItemType Directory -Force "$($work.FullName)\kfenetre" | Out-Null
        foreach ($h in $b.coreHeaders) { Copy-Item "$repo\src\core\$h" "$($work.FullName)\kfenetre\" }
    }
    python "$repo\tools\kde_translations.py" $work.FullName
    if ($LASTEXITCODE) { Write-Host "::warning::the gaps in the translations of $($b.pkg) were not filled" }
    foreach ($n in $b.patches) {
        $p = (Get-ChildItem "$repo\patches\upstream" -Filter "$n-*.patch").FullName
        Write-Host "applying $p in $($work.FullName)"
        # Some patches were generated against a tree without tooling dotfiles (.clang-format, .vim-template:cpp ...);
        # those sections would "create" files that already exist (or have invalid Windows names): drop them.
        $text = [IO.File]::ReadAllText($p)
        $sections = [regex]::Split($text, '(?m)^(?=diff )')
        $kept = $sections | Where-Object { $_ -notmatch '^diff [^\n]* a/(?:[^/\n]+/)*\.[^/\n]*\s' }
        $tmp = Join-Path $env:TEMP "kf-$n.patch"
        [IO.File]::WriteAllText($tmp, ($kept -join ''), (New-Object Text.UTF8Encoding $false))
        & $patch -p1 --binary -N -d $work.FullName -i $tmp
        if ($LASTEXITCODE) { throw "patch $n failed for $($b.pkg)" }
    }
    try { Invoke-Craft --target $b.target --configure --make --install --qmerge $b.pkg }
    catch {
        $failure = $_
        $lastOutput = $script:tail.ToArray()
        try { Show-AllErrors $b.pkg } catch { Write-Host "could not list the errors: $_" }
        $script:tail = New-Object System.Collections.Generic.Queue[string] (,[string[]]$lastOutput)
        throw $failure
    }
    EndStep
    Write-Host ("$($b.pkg) done, {0:n1} GB free on the disk" -f ((Get-Item $CraftRoot).PSDrive.Free / 1GB))
}
# Later packages: note the failure and go on, so that one run finds the errors of all packages. Nothing is packaged after a failure.
$script:failed = @()
function Build-OrNote($b) {
    try { Build-Patched $b }
    catch {
        EndStep
        Write-Host "::error::$($b.pkg) was not built: $_"
        $script:failed += $b.pkg
    }
}
$early = $builds | Select-Object -First 3
$later = $builds | Select-Object -Skip 3
foreach ($b in $early) { Build-Patched $b }
# Shows early in the log whether the compiler cache works
if ($env:KFENETRE_SCCACHE) { & $sccache --show-stats }

# KDE's prebuilt FFmpeg is configured with --enable-nonfree, so its licence forbids redistribution. blueprint-edits.patch
# drops that option (OpenSSL >= 3 only needs --enable-version3); build it here, before anything pulls in the cached binary.
function Assert-FFmpegLicense {
    $dlls = @(Get-ChildItem "$CraftRoot\bin" -Filter "avcodec-*.dll")
    if (-not $dlls) { throw "FFmpeg (avcodec) not found in $CraftRoot\bin" }
    foreach ($dll in $dlls) {
        $text = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($dll.FullName))
        if ($text.Contains("nonfree and unredistributable")) { throw "$($dll.Name) is a nonfree FFmpeg build and must not be packaged" }
        if (-not $text.Contains("GPL version 3 or later")) { throw "$($dll.Name): unexpected FFmpeg licence" }
        Write-Host "$($dll.Name): GPL version 3 or later"
    }
}
Step "Build FFmpeg without nonfree code"
Invoke-Craft --install-deps libs/ffmpeg
# It takes over ten minutes and rarely changes, so use the one from an earlier build (-FFmpegCache). The name of its
# folder depends on our edits, on the recipes of FFmpeg and of the libraries it uses, and on the compiler.
$kept = $null
if ($FFmpegCache) {
    $recipes = @("libs/ffmpeg") + @([regex]::Matches([IO.File]::ReadAllText("$bp\libs\ffmpeg\ffmpeg.py"), 'Dependencies\["(libs/[^"]+)"\]') | ForEach-Object { $_.Groups[1].Value })
    $parts = @($Abi, (Get-FileHash "$repo\craft\blueprints\blueprint-edits.patch").Hash)
    foreach ($r in $recipes | Sort-Object -Unique) {
        # Libraries for other systems, or whose recipe is part of Craft itself, have no folder here
        $tree = if (Test-Path "$bp\$r") { git -C $bp rev-parse "HEAD:$r" } else { "-" }
        if (-not $tree) { throw "could not read the version of the recipe $r" }
        $parts += "$r $tree"
    }
    $sha = [Security.Cryptography.SHA256]::Create()
    $key = -join ($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($parts -join "`n"))[0..9] | ForEach-Object { $_.ToString("x2") })
    $kept = "$FFmpegCache\$key"
    if ($env:GITHUB_OUTPUT) { "ffmpeg=$key" | Out-File -Append -Encoding utf8 $env:GITHUB_OUTPUT }
}
$ffmpegBuild = "$CraftRoot\build\libs\ffmpeg"
if ($kept -and (Test-Path "$kept\image-*")) {
    Write-Host "using the FFmpeg of an earlier build: $kept"
    New-Item -ItemType Directory -Force $ffmpegBuild | Out-Null
    Copy-Item -Recurse -Force "$kept\image-*" $ffmpegBuild
    Invoke-Craft --qmerge libs/ffmpeg
} else {
    Invoke-Craft --no-cache libs/ffmpeg
    if ($kept) {
        if (Test-Path $FFmpegCache) { Move-Item $FFmpegCache "$FFmpegCache-old" } # keep only the new one
        New-Item -ItemType Directory -Force $kept | Out-Null
        Copy-Item -Recurse -Force "$ffmpegBuild\image-*" $kept
        if (-not (Test-Path "$kept\image-*")) { throw "the folder with the built FFmpeg was not found" }
    }
}
Assert-FFmpegLicense
EndStep

# ---- 4. extra prebuilt dependencies that the (modified) blueprints do not pull in by themselves -------------------------
Step "Extra dependencies from the binary cache"
# craft/preinstall.txt = every Qt/KF6 package installed on the dev PC (minus the ones we build from patched source)
$pre = Get-Content "$repo\craft\preinstall.txt" | Where-Object { $_ -and $_ -notmatch '^#' }
Invoke-Craft @pre
# KDE Plasma/application packages that plasma-workspace needs but its blueprint does not list
Invoke-Craft kde/plasma/plasma-activities kde/plasma/knighttime kde/unreleased/kirigami-addons kde/applications/libkexiv2
EndStep

foreach ($b in $later) {
    if ($b.pkg -eq "plasma-workspace") {
        # System monitor widgets: the sensor libraries of libksysguard. Without them plasma-workspace leaves those widgets out.
        try { Build-Patched @{ pkg = "libksysguard"; target = $PlasmaTarget; patches = @("0044") } }
        catch { EndStep; Write-Host "::warning::libksysguard was not built, the system monitor widgets are left out: $_" }
        # The list of results in KRunner, which plasma-workspace builds
        try { Build-Patched @{ pkg = "milou"; target = $PlasmaTarget; patches = @() } }
        catch { EndStep; Write-Host "::warning::Milou was not built, KRunner will not open: $_" }
    }
    if ($b.pkg -eq "plasma-desktop" -and $script:failed) { Write-Host "::warning::plasma-desktop needs plasma-workspace: skipped"; continue }
    if ($b.pkg -in "plasma-workspace", "plasma-desktop") { Build-OrNote $b } else { Build-Patched $b }
}
# Applications (their dependencies are all installed by now)
Step "KAuth"; Invoke-Craft kde/frameworks/tier2/kauth; EndStep
Build-OrNote @{ pkg = "dolphin"; target = "26.12.0"; patches = @("0040", "0050", "0090", "0110"); platformTheme = $true }
Build-OrNote @{ pkg = "systemsettings"; target = $PlasmaTarget; patches = @("0021", "0052", "0071"); platformTheme = $true }
# Breeze has the widget style and the color schemes that the Colors and Global Theme pages offer. The rest works without them.
try { Build-Patched @{ pkg = "breeze"; target = $PlasmaTarget; patches = @("0051") } }
catch { EndStep; Write-Host "::warning::Breeze was not built, its style is missing and the Colors page will be empty: $_" }
# Not patched but built from the overlays
foreach ($pkg in "kauth", "krunner", "breeze-icons", "knighttime") { Step "Build $pkg"; Invoke-Craft $pkg; EndStep }

# The Breeze Dark icon theme: Craft installs only the icons in KF6BreezeIcons.dll, which has just Breeze. Without this theme
# KDE programs draw black icons on dark windows when it is chosen, as the Breeze Dark Global Theme does.
New-Item -ItemType Directory -Force "$CraftRoot\bin\data\icons" | Out-Null
Copy-Item -Recurse -Force "$repo\craft\overlay-files\icons\*" "$CraftRoot\bin\data\icons\"

# Win+E and Win+I in Hidden Mode: KDE installs these as links, which Craft cannot make on Windows
$dst = "$CraftRoot\bin\data\kglobalaccel"
New-Item -ItemType Directory -Force $dst | Out-Null
foreach ($n in "org.kde.dolphin.desktop", "systemsettings.desktop") {
    if (Test-Path "$CraftRoot\bin\data\applications\$n") { Copy-Item "$CraftRoot\bin\data\applications\$n" $dst -Force }
    else { Write-Host "::warning::$n was not found, its global shortcut is missing" }
}

# ---- 5. helper processes ---------------------------------------------------------------------------------------------
# A failure here is noted, and the rest is still built and packaged to find all errors. The build then fails at the end.
$coreFailed = @($script:failed)
function Note-Failure($what) { Write-Host "::error::$what"; $script:failed += $what }
Step "kfenetre helpers"
foreach ($p in "globalaccel", "tray") {
    cmake -S "$repo\src\$p" -B "$repo\build\$p" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_PREFIX_PATH=$CraftRoot"
    cmake --build "$repo\build\$p"
    if ($LASTEXITCODE) { Note-Failure "build of kfenetre-$p failed" }
    else { Copy-Item "$repo\build\$p\kfenetre-$p.exe" "$CraftRoot\bin\" -Force }
}
# KConfig loads it when a program ends. Without it, every KDE program stays as a dead process.
cmake -S "$repo\src\exitguard" -B "$repo\build\exitguard" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
if (-not $LASTEXITCODE) { cmake --build "$repo\build\exitguard" }
if ($LASTEXITCODE) { Note-Failure "build of kfenetre-exit failed" }
else { Copy-Item "$repo\build\exitguard\kfenetre-exit.dll" "$CraftRoot\bin\" -Force }
# The default wallpaper type of our libplasma, so it has to be there
$build = "$repo\build\wallpaper"
cmake -S "$repo\src\wallpaper" -B $build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_PREFIX_PATH=$CraftRoot" "-DCMAKE_INSTALL_PREFIX=$CraftRoot" -DKDE_INSTALL_USE_QT_SYS_PATHS=ON -DBUILD_TESTING=OFF
if (-not $LASTEXITCODE) { cmake --build $build -- -k 0 }
if (-not $LASTEXITCODE) { cmake --install $build }
if ($LASTEXITCODE) { Note-Failure "build of the wallpaper type failed" }
foreach ($f in "qml\org\kfenetre\wallpaper\qmldir", "bin\data\plasma\wallpapers\org.kfenetre.windowswallpaper\metadata.json") {
    if (-not (Test-Path "$CraftRoot\$f")) { Note-Failure "the wallpaper type did not install $f" }
}
# KDE's fonts, style, icons and colors in Dolphin and System Settings. Without it, they look like other Windows programs.
$build = "$repo\build\platformtheme"
cmake -S "$repo\src\platformtheme" -B $build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_PREFIX_PATH=$CraftRoot" "-DCMAKE_INSTALL_PREFIX=$CraftRoot"
if (-not $LASTEXITCODE) { cmake --build $build -- -k 0 }
if (-not $LASTEXITCODE) { cmake --install $build }
if ($LASTEXITCODE) { Write-Host "::warning::the platform theme was not built, KDE's fonts and style have no effect" }
elseif (-not (Test-Path "$CraftRoot\plugins\kfenetre-apps\platformthemes\kfenetre-platformtheme.dll")) { Write-Host "::warning::the platform theme was installed somewhere else" }
# File search in the launcher: without it, the package is still usable
$build = "$repo\build\windowssearch"
cmake -S "$repo\src\runners\windowssearch" -B $build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_PREFIX_PATH=$CraftRoot" "-DCMAKE_INSTALL_PREFIX=$CraftRoot" -DKDE_INSTALL_USE_QT_SYS_PATHS=ON -DBUILD_TESTING=OFF
if (-not $LASTEXITCODE) { cmake --build $build -- -k 0 }
if (-not $LASTEXITCODE) { cmake --install $build }
if ($LASTEXITCODE) { Write-Host "::warning::the file search was not built" }
elseif (-not (Test-Path "$CraftRoot\plugins\kf6\krunner\krunner_windowssearch.dll")) { Write-Host "::warning::the file search was installed somewhere else" }
# Translations of our own texts. Without them, the package is still usable: these texts are in English.
python "$repo\tools\update-translations.py" --check
if ($LASTEXITCODE) { Write-Host "::warning::a text of KFenetre changed without its translations: run python tools\update-translations.py" }
$build = "$repo\build\po"
cmake -S "$repo\po" -B $build -G Ninja "-DCMAKE_PREFIX_PATH=$CraftRoot" "-DCMAKE_INSTALL_PREFIX=$CraftRoot"
if (-not $LASTEXITCODE) { cmake --build $build }
if (-not $LASTEXITCODE) { cmake --install $build }
if ($LASTEXITCODE) { Write-Host "::warning::the translations of the KFenetre texts were not built" }
# Tray widgets: each one is a separate plugin, so build them one by one. A widget that fails is left out of the package.
foreach ($a in "volume", "battery", "network", "bluetooth", "brightness") {
    $build = "$repo\build\applets-$a"
    cmake -S "$repo\src\applets-backends" -B $build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_PREFIX_PATH=$CraftRoot" "-DCMAKE_INSTALL_PREFIX=$CraftRoot" -DKDE_INSTALL_USE_QT_SYS_PATHS=ON -DBUILD_TESTING=OFF "-DKFENETRE_APPLETS=$a"
    if (-not $LASTEXITCODE) { cmake --build $build -- -k 0 }
    if (-not $LASTEXITCODE) { cmake --install $build }
    if ($LASTEXITCODE) { Write-Host "::warning::tray widget $a was not built" }
    elseif (-not (Test-Path "$CraftRoot\plugins\plasma\applets\org.kfenetre.$a.dll")) { Write-Host "::warning::tray widget $a was installed somewhere else" }
}
# Only the media widget needs this one: without it, the package is still usable
cmake -S "$repo\src\mprisbridge" -B "$repo\build\mprisbridge" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_PREFIX_PATH=$CraftRoot"
cmake --build "$repo\build\mprisbridge"
if ($LASTEXITCODE) { Write-Host "::warning::kfenetre-mprisbridge was not built, the media widget will find no players" }
else { Copy-Item "$repo\build\mprisbridge\kfenetre-mprisbridge.exe" "$CraftRoot\bin\" -Force }
# Sensors for the system monitor widgets. Only useful with libksysguard.
if (Test-Path "$CraftRoot\lib\cmake\KSysGuard\KSysGuardConfig.cmake") {
    cmake -S "$repo\src\sysstats" -B "$repo\build\sysstats" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_PREFIX_PATH=$CraftRoot"
    if (-not $LASTEXITCODE) { cmake --build "$repo\build\sysstats" }
    if ($LASTEXITCODE) { Write-Host "::warning::kfenetre-sysstats was not built, the system monitor widgets will show no values" }
    else {
        Copy-Item "$repo\build\sysstats\kfenetre-sysstats.exe" "$CraftRoot\bin\" -Force
        # lets dbus-daemon start it again if it ever stops
        New-Item -ItemType Directory -Force "$CraftRoot\bin\data\dbus-1\services" | Out-Null
        Copy-Item "$repo\src\sysstats\org.kde.ksystemstats1.service" "$CraftRoot\bin\data\dbus-1\services\" -Force
    }
}
# Notifications of Windows programs in Plasma, off by default: without it, the package is still usable
cmake -S "$repo\src\toastmirror" -B "$repo\build\toastmirror" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_PREFIX_PATH=$CraftRoot"
if (-not $LASTEXITCODE) { cmake --build "$repo\build\toastmirror" }
if ($LASTEXITCODE) { Write-Host "::warning::kfenetre-toastmirror was not built, Windows notifications cannot be shown in Plasma" }
else { Copy-Item "$repo\build\toastmirror\kfenetre-toastmirror.exe" "$CraftRoot\bin\" -Force }
# Window tiling, off by default: without it, the package is still usable, and the options window does not offer it
cmake -S "$repo\src\wm" -B "$repo\build\wm" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_PREFIX_PATH=$CraftRoot"
if (-not $LASTEXITCODE) { cmake --build "$repo\build\wm" -- -k 0 }
if ($LASTEXITCODE) { Write-Host "::warning::kfenetre-wm was not built, windows cannot be tiled" }
else { Copy-Item "$repo\build\wm\kfenetre-wm.exe" "$CraftRoot\bin\" -Force }
# Options window. The installer makes its Start menu entry only if it is there
cmake -S "$repo\src\options" -B "$repo\build\options" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-DCMAKE_PREFIX_PATH=$CraftRoot"
if (-not $LASTEXITCODE) { cmake --build "$repo\build\options" }
if ($LASTEXITCODE) { Write-Host "::warning::kfenetre-options was not built, the options can only be changed with commands" }
else { Copy-Item "$repo\build\options\kfenetre-options.exe" "$CraftRoot\bin\" -Force }
# kfenetre-session (watchdog / Hidden Mode / recovery hotkey), kfenetre-ctl and kfenetre-appsync come from the repository's own CMake build
cmake -S $repo -B "$repo\build\repo" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DKFENETRE_BUILD_TESTS=ON
cmake --build "$repo\build\repo"
if ($LASTEXITCODE) { throw "build of kfenetre-session / kfenetre-ctl failed" }
ctest --test-dir "$repo\build\repo" --output-on-failure
if ($LASTEXITCODE) { Note-Failure "unit tests failed" }
Copy-Item "$repo\build\repo\src\session\kfenetre-session.exe", "$repo\build\repo\src\tools\kfenetre-ctl\kfenetre-ctl.exe", "$repo\build\repo\src\apps\kfenetre-appsync.exe", "$repo\build\repo\src\accounts\kfenetre-accounts.exe" "$CraftRoot\bin\" -Force
# The texts of the message boxes of kfenetre-session in all languages (the program has no KI18n). bin\data is packaged whole
New-Item -ItemType Directory -Force "$CraftRoot\bin\data\kfenetre" | Out-Null
Copy-Item "$repo\po\session-messages.txt" "$CraftRoot\bin\data\kfenetre\" -Force
EndStep

if ($coreFailed) { throw "not built: $($script:failed -join ', '). The errors are above" }

# ---- 5b. notification sounds -----------------------------------------------------------------------------------------
# KNotifications plays its sounds with PlaySound, which cannot play Ogg Vorbis. Convert the Ocean sound theme of Plasma
# (CC-BY-SA-4.0) to .wav with the ffmpeg that Craft built (only the .wav files are packaged, not ffmpeg.exe).
# A failure here only costs the sounds: the package works without them.
Step "Notification sounds"
$eap = $ErrorActionPreference
$ErrorActionPreference = "Continue"
try {
    $ffmpeg = @("$CraftRoot\bin\ffmpeg.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $ffmpeg) { $ffmpeg = (Get-Command ffmpeg -ErrorAction SilentlyContinue).Source }
    if (-not $ffmpeg) { throw "ffmpeg.exe was not found" }
    $snd = Join-Path $env:TEMP "kf-ocean-sounds"
    Remove-Item -Recurse -Force $snd -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force $snd | Out-Null
    Invoke-WebRequest "https://download.kde.org/stable/plasma/$PlasmaTarget/ocean-sound-theme-$PlasmaTarget.tar.xz" -OutFile "$snd\theme.tar.xz"
    # The theme has some links (bell.oga ...). Without the right to make links tar reports an error: only the real files are used.
    tar -xf "$snd\theme.tar.xz" -C $snd *> $null
    $theme = "$snd\ocean-sound-theme-$PlasmaTarget"
    $dst = "$CraftRoot\bin\data\sounds\ocean"
    New-Item -ItemType Directory -Force "$dst\stereo" | Out-Null
    $count = 0
    foreach ($f in Get-ChildItem "$theme\ocean\stereo" -Filter "*.oga" -File | Where-Object { $_.Length -gt 0 -and -not $_.LinkType }) {
        & $ffmpeg -nostdin -v error -y -i $f.FullName -map_metadata -1 -bitexact -c:a pcm_s16le "$dst\stereo\$($f.BaseName).wav" *> $null
        if ($LASTEXITCODE) { Write-Host "::warning::$($f.Name) was not converted" } else { $count++ }
    }
    if ($count -lt 20) { throw "only $count sounds were converted" }
    # CC-BY-SA-4.0: licence text, author and the note that the files were changed
    Copy-Item "$theme\LICENSES\CC-BY-SA-4.0.txt" "$dst\LICENSE-CC-BY-SA-4.0.txt" -Force
    $notice = @("Ocean sound theme of KDE Plasma $PlasmaTarget (https://invent.kde.org/plasma/ocean-sound-theme), licensed under",
                "CC-BY-SA-4.0 (LICENSE-CC-BY-SA-4.0.txt). KFenetre changed the files: .oga (Ogg Vorbis) converted to .wav (PCM, 16 bit).",
                "Copyright of the sounds:")
    $notice += Get-ChildItem "$theme\ocean\stereo" -Filter "*.license" -File | ForEach-Object { Get-Content $_.FullName -Encoding UTF8 } |
        Where-Object { $_ -match '^SPDX-FileCopyrightText:' } | ForEach-Object { $_ -replace '\s*<[^>]*>\s*$', '' } | Sort-Object -Unique
    $notice | Set-Content "$dst\README.txt" -Encoding UTF8
    Write-Host "converted $count sounds to $dst"
} catch {
    Write-Host "::warning::the notification sounds were not made, notifications stay silent: $_"
} finally {
    $ErrorActionPreference = $eap
}
EndStep

# ---- 6. packages -----------------------------------------------------------------------------------------------------
Step "Package"
Assert-FFmpegLicense
$out = Join-Path $repo "dist"
& "$PSScriptRoot\package.ps1" -CraftRoot $CraftRoot -Out $out -Version $Version -LicenseCheck $LicenseCheck -LicenseTimeLimit $(if ($Release) { 0 } else { 120 })
$stage = Join-Path $out "KFenetre-$Version"
$iscc = (Get-Command iscc -ErrorAction SilentlyContinue).Source
if (-not $iscc) { $iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" }
& $iscc "/DStage=$stage" "/DVersion=$Version" "/O$out" "$repo\installer\kfenetre.iss"
if ($LASTEXITCODE) { throw "Inno Setup failed" }
Write-Host ("{0:n1} GB free on the disk" -f ((Get-Item $CraftRoot).PSDrive.Free / 1GB))
if ($script:failed) { throw "failed: $($script:failed -join ', '). The errors are above" }
EndStep
} catch {
    $msg = $_.Exception.Message + " || last output: " + (($script:tail.ToArray() | ForEach-Object { $_ -replace '[\r\n%]', ' ' }) -join " // ")
    Write-Host "::error title=ci-build failed::$msg"
    if ($env:GITHUB_STEP_SUMMARY) { "## ci-build failed`n$msg" | Out-File -Append $env:GITHUB_STEP_SUMMARY }
    exit 1
}
