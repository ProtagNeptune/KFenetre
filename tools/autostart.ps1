<#
 Starts KFenetre when this user signs in to Windows, or stops doing so.
   powershell -NoProfile -ExecutionPolicy Bypass -File autostart.ps1 -Action On|Off|Status
 On uses a scheduled task of this user: it starts sooner than the programs in the startup list of Windows, which wait for
 Explorer. If Windows refuses the task, On uses that startup list (HKCU\...\Run). Neither needs administrator rights.
 Off removes both. Explorer stays the shell of Windows in every case.
 kfenetre-session --autostart does not start Plasma if the last three starts failed.
#>
param([Parameter(Mandatory = $true)][ValidateSet("On", "Off", "Status")][string]$Action,
    [string]$Dest)
$ErrorActionPreference = "Stop"
# Not as a default value: Windows PowerShell 5.1 does not know $PSScriptRoot there yet
if (-not $Dest) { $Dest = Split-Path -Parent $PSScriptRoot }
$name = "KFenetre at sign-in ($env:USERNAME)"
$run = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
$exe = Join-Path $Dest "runtime\bin\kfenetre-session.exe"
$arguments = "--autostart" # the mode is in %LOCALAPPDATA%\kfenetre\session.ini

function Get-Task { Get-ScheduledTask -TaskName $name -TaskPath "\" -ErrorAction SilentlyContinue }
function Get-RunEntry { (Get-ItemProperty $run -ErrorAction SilentlyContinue).KFenetre }

if ($Action -eq "Status") {
    $task = Get-Task
    if ($task -and $task.State -ne "Disabled") { "on: scheduled task, $($task.State), $($task.Actions[0].Execute) $($task.Actions[0].Arguments)" }
    elseif (Get-RunEntry) { "on: startup list of Windows, $(Get-RunEntry)" }
    else { "off" }
    return
}

$task = Get-Task
if ($Action -eq "Off") {
    if ($task) { Unregister-ScheduledTask -TaskName $name -TaskPath "\" -Confirm:$false }
    if (Get-RunEntry) { Remove-ItemProperty $run -Name KFenetre }
    "off"
    return
}

if (-not (Test-Path -LiteralPath $exe)) { throw "$exe does not exist" }
# The user asks for it again: three earlier failures must not keep it off
$failures = "$env:LOCALAPPDATA\kfenetre\failed-starts.txt"
try {
    $user = [Security.Principal.WindowsIdentity]::GetCurrent().Name
    $register = @{
        TaskName    = $name
        TaskPath    = "\"
        Description = "Starts KFenetre (KDE Plasma) when $env:USERNAME signs in. Explorer keeps running."
        Action      = New-ScheduledTaskAction -Execute $exe -Argument $arguments -WorkingDirectory $Dest
        # With a user: a trigger for every user needs administrator rights
        Trigger     = New-ScheduledTaskTrigger -AtLogOn -User $user
        Principal   = New-ScheduledTaskPrincipal -UserId $user -LogonType Interactive -RunLevel Limited
        # The defaults of Windows would not start it on battery, end it after three days and give it a low priority
        Settings    = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero) -Priority 5 -MultipleInstances IgnoreNew
    }
    Register-ScheduledTask @register -Force | Out-Null
    Remove-Item -LiteralPath $failures -ErrorAction SilentlyContinue
} catch {
    if ($task) { throw }
    New-ItemProperty $run -Name KFenetre -PropertyType String -Value "`"$exe`" $arguments" -Force | Out-Null
    Remove-Item -LiteralPath $failures -ErrorAction SilentlyContinue
    "on: startup list of Windows, because the scheduled task was refused: $($_.Exception.Message)"
    return
}
if (Get-RunEntry) { Remove-ItemProperty $run -Name KFenetre }
"on: scheduled task"
