$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$cli = Join-Path $root 'gta6master-cli.exe'
$logDir = Join-Path $env:APPDATA 'gta6master'
$log = Join-Path $logDir 'auto-inject.log'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

function Write-Log([string]$Message) {
    Add-Content -LiteralPath $log -Value ("[{0}] {1}" -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $Message)
}

if (!(Test-Path -LiteralPath $cli -PathType Leaf)) {
    Write-Log "ERROR: gta6master-cli.exe not found beside this script."
    exit 1
}

Write-Log "Auto-inject monitor started. Waiting for the Leila game window."
$attachedPid = 0
$lastAttempt = @{}

while ($true) {
    $candidates = @(Get-Process -Name 'leila' -ErrorAction SilentlyContinue |
        Where-Object {
            $_.Id -ne $PID -and
            $_.MainWindowHandle -ne 0 -and
            $_.MainWindowTitle -like 'Leila | *'
        })

    if ($attachedPid -ne 0) {
        $stillRunning = Get-Process -Id $attachedPid -ErrorAction SilentlyContinue
        if (!$stillRunning) {
            Write-Log "Game process $attachedPid exited. Waiting for the next game session."
            $attachedPid = 0
        }
    }

    foreach ($game in $candidates) {
        if ($attachedPid -eq $game.Id) { continue }
        if ($lastAttempt.ContainsKey([int]$game.Id) -and
            ((Get-Date) - $lastAttempt[[int]$game.Id]).TotalSeconds -lt 12) { continue }

        $lastAttempt[[int]$game.Id] = Get-Date
        Write-Log "Found Leila game window (PID $($game.Id)): $($game.MainWindowTitle)"
        $output = & $cli attach ([string]$game.Id) 2>&1
        $exitCode = $LASTEXITCODE
        foreach ($line in $output) { Write-Log ([string]$line) }

        if ($exitCode -eq 0) {
            $attachedPid = [int]$game.Id
            Write-Log "SUCCESS: DLL attached to PID $attachedPid. No repeat injection will be attempted for this session."
            break
        } else {
            Write-Log "Attach attempt for PID $($game.Id) returned exit code $exitCode. Will retry."
        }
    }

    Start-Sleep -Seconds 3
}
