<#
 A Plasma that fails must not start at every sign-in. Runs kfenetre-session with a launcher that fails at once.
   powershell -NoProfile -ExecutionPolicy Bypass -File tests\win\test-failed-starts.ps1 -Session <kfenetre-session.exe>
 For a test machine or CI: it uses Hybrid Mode, so the taskbar stays as it is, but writes to %LOCALAPPDATA%\kfenetre.
#>
param([Parameter(Mandatory = $true)][string]$Session)
$ErrorActionPreference = "Stop"
$state = Join-Path $env:LOCALAPPDATA "kfenetre"
$count = Join-Path $state "failed-starts.txt"
$log = Join-Path $state "session.log"
if (Test-Path $count) { throw "$count exists: this machine has a KFenetre with failed starts" }
$folder = Join-Path ([IO.Path]::GetTempPath()) ("kfenetre-start-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory $folder | Out-Null
$failed = 0
function Check($text, $ok) { if (-not $ok) { $script:failed++ }; Write-Host "$(if ($ok) { 'ok    ' } else { 'FAILED' }) $text" }
function Start-Session($launcher) { Start-Process $Session "--mode hybrid --autostart --launcher `"$folder\$launcher`"" -PassThru }
try {
    Set-Content "$folder\bad.cmd" "@exit /b 1"
    Set-Content "$folder\closed.cmd" "@exit /b 0"
    foreach ($i in 1, 2) {
        $p = Start-Session "bad.cmd"
        Check "start $i ends by itself" ($p.WaitForExit(40000))
        Check "start $i gives up after three crashes (exit code $($p.ExitCode))" ($p.ExitCode -eq 5)
        Check "failed starts: $i" ((Get-Content $count) -eq "$i")
    }
    $p = Start-Session "closed.cmd"
    Check "a Plasma that is closed ends the session" ($p.WaitForExit(40000) -and $p.ExitCode -eq 0)
    Check "that is not a failure" ((Get-Content $count) -eq "2")
    $p = Start-Session "bad.cmd"
    Check "the third failure is counted" ($p.WaitForExit(40000) -and (Get-Content $count) -eq "3")
    # Now it only shows a message, and stays until someone closes it
    $p = Start-Session "bad.cmd"
    Start-Sleep 4
    $last = @(Get-Content $log -Tail 2) # skipped, then the language of the message
    Check "the fourth start is skipped" ($last[0] -match "not starting at sign-in" -and $last[1] -match "message session/failed-starts")
    Check "a message is shown" (-not $p.HasExited)
    if (-not $p.HasExited) { $p.Kill() }
} finally {
    Remove-Item -Recurse -Force $folder
    Remove-Item $count -ErrorAction SilentlyContinue
}
if ($failed) { Write-Host "$failed checks failed"; exit 1 }
Write-Host "all checks passed"
