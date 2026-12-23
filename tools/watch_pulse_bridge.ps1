param(
    [string]$DeviceAddr = "",
    [string]$AdbPath = "",
    [string]$OutFile = "C:\Program Files (x86)\Steam\steamapps\common\Geometry Dash\geode\config\doggie.watch-pulse\bpm.txt",
    [switch]$Quiet
)

# Single-instance guard so autostart and manual launch never collide.
$createdNew = $false
$mutex = New-Object System.Threading.Mutex($true, "Local\WatchPulseBridgeSingleton", [ref]$createdNew)
if (-not $createdNew) {
    if (-not $Quiet) {
        Write-Host "[INFO] Watch Pulse Bridge is already running in the background." -ForegroundColor Yellow
    }
    exit 0
}

try {
    if (-not $Quiet) {
        $Host.UI.RawUI.WindowTitle = "Watch Pulse Bridge (Redmi Watch 5 Lite -> Geometry Dash)"
    }

    if (-not $AdbPath -and $env:WATCH_PULSE_ADB) {
        $AdbPath = $env:WATCH_PULSE_ADB
    }
    if (-not $AdbPath) {
        $localAdbConfig = Join-Path $PSScriptRoot "adb_path.txt"
        if (Test-Path $localAdbConfig) {
            $candidate = (Get-Content -Path $localAdbConfig -TotalCount 1).Trim()
            if ($candidate) {
                $AdbPath = $candidate
            }
        }
    }
    if (-not $AdbPath -or -not (Test-Path $AdbPath)) {
        $cmd = Get-Command adb -ErrorAction SilentlyContinue
        if ($cmd) {
            $AdbPath = $cmd.Source
        } else {
            if (-not $Quiet) {
                Write-Host "[ERR] adb.exe not found. Add adb to PATH, pass -AdbPath, set WATCH_PULSE_ADB, or create tools\adb_path.txt." -ForegroundColor Red
                Read-Host "Press Enter to exit"
            }
            exit 1
        }
    }

    $outDir = Split-Path -Parent $OutFile
    if (-not (Test-Path $outDir)) {
        New-Item -ItemType Directory -Force -Path $outDir | Out-Null
    }

    function Invoke-AdbCapture([string]$adbArgs) {
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = $AdbPath
        $psi.Arguments = $adbArgs
        $psi.RedirectStandardOutput = $true
        $psi.RedirectStandardError = $true
        $psi.UseShellExecute = $false
        $psi.CreateNoWindow = $true
        $p = New-Object System.Diagnostics.Process
        $p.StartInfo = $psi
        [void]$p.Start()
        $out = $p.StandardOutput.ReadToEnd()
        $p.WaitForExit(5000) | Out-Null
        if (-not $p.HasExited) {
            try { $p.Kill() } catch {}
        }
        $p.Dispose()
        return $out
    }

    function Write-BpmAtomic([int]$bpm) {
        $tmp = "$OutFile.tmp"
        [System.IO.File]::WriteAllText($tmp, "$bpm", [System.Text.Encoding]::ASCII)
        Move-Item -Path $tmp -Destination $OutFile -Force
    }

    function Get-TargetSerial {
        $devs = (Invoke-AdbCapture "devices") -split "`r?`n"
        $offlineEntries = @()
        $usbSerial = $null

        foreach ($line in $devs) {
            if ($line -match '^(\S+_adb-tls-connect\._tcp)\s+device$') {
                return $matches[1]
            }
        }
        foreach ($line in $devs) {
            if ($line -match '^(\S+:\d+)\s+device$') {
                return $matches[1]
            }
        }
        foreach ($line in $devs) {
            if ($line -match '^(\S+)\s+device$' -and $matches[1] -ne 'List') {
                $usbSerial = $matches[1]
                break
            }
        }
        if ($usbSerial) {
            return $usbSerial
        }

        foreach ($line in $devs) {
            if ($line -match '^(\S+)\s+offline$') {
                $id = $matches[1]
                if ($id -match '_adb-tls-connect\._tcp$' -or $id -match '^\S+:\d+$') {
                    $offlineEntries += $id
                }
            }
        }
        foreach ($stale in $offlineEntries) {
            [void](Invoke-AdbCapture "disconnect $stale")
        }

        $mdns = (Invoke-AdbCapture "mdns services") -split "`r?`n"
        foreach ($line in $mdns) {
            if ($line -match '_adb-tls-connect\._tcp\s+(\d+\.\d+\.\d+\.\d+:\d+)') {
                $addr = $matches[1]
                [void](Invoke-AdbCapture "connect $addr")
                Start-Sleep -Milliseconds 800
                $check = Invoke-AdbCapture "devices"
                if ($check -match ([regex]::Escape($addr) + "\s+device")) {
                    return $addr
                }
            }
        }
        if ($DeviceAddr) {
            [void](Invoke-AdbCapture "connect $DeviceAddr")
            Start-Sleep -Milliseconds 800
            $check = Invoke-AdbCapture "devices"
            if ($check -match ([regex]::Escape($DeviceAddr) + "\s+device")) {
                return $DeviceAddr
            }
        }
        return $null
    }

    if (-not $Quiet) {
        Write-Host "=== Watch Pulse Bridge ===" -ForegroundColor Cyan
        Write-Host "Output : $OutFile"
        Write-Host "ADB    : $AdbPath"
        Write-Host "Tip    : Start a workout in Mi Fitness on your phone (e.g. Outdoor Run / Walking)."
        Write-Host "         Press Ctrl+C to stop."
        Write-Host ""
    }

    [void](Invoke-AdbCapture "start-server")

    while ($true) {
        $serial = Get-TargetSerial
        if (-not $serial) {
            if (-not $Quiet) {
                $hint = if ($DeviceAddr) { " ($DeviceAddr)" } else { " (mDNS / USB)" }
                Write-Host "[WAIT] Phone not found via ADB$hint. Retrying in 5s..." -ForegroundColor Yellow
            }
            Start-Sleep -Seconds 5
            continue
        }

        if (-not $Quiet) {
            Write-Host "[OK] Connected to $serial - listening for live heart rate..." -ForegroundColor Green
        }

        $lastBpm = 0
        $lastWrite = [DateTime]::MinValue

        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = $AdbPath
        $psi.Arguments = "-s `"$serial`" shell `"logcat -T 1 | grep -E --line-buffered 'onReceiverMainWearData:WearSportData'`""
        $psi.RedirectStandardOutput = $true
        $psi.RedirectStandardError = $true
        $psi.UseShellExecute = $false
        $psi.CreateNoWindow = $true

        $proc = New-Object System.Diagnostics.Process
        $proc.StartInfo = $psi
        [void]$proc.Start()

        try {
            while (-not $proc.HasExited) {
                $line = $proc.StandardOutput.ReadLine()
                if ($null -eq $line) { break }
                if ($line -match '\bhr=(\d{2,3})\b') {
                    $bpm = [int]$matches[1]
                    if ($bpm -ge 20 -and $bpm -le 360) {
                        $now = Get-Date
                        if ($bpm -ne $lastBpm -or ($now - $lastWrite).TotalSeconds -ge 1.0) {
                            Write-BpmAtomic $bpm
                            $lastBpm = $bpm
                            $lastWrite = $now
                            if (-not $Quiet) {
                                $color = if ($bpm -le 70) { "Cyan" } elseif ($bpm -lt 80) { "DarkCyan" } elseif ($bpm -lt 100) { "Green" } else { "Red" }
                                Write-Host ("[{0:HH:mm:ss}] BPM = {1}" -f $now, $bpm) -ForegroundColor $color
                            }
                        }
                    }
                }
            }
        } finally {
            if (-not $proc.HasExited) {
                try { $proc.Kill() } catch {}
            }
            $proc.Dispose()
        }

        if (-not $Quiet) {
            Write-Host "[WARN] Stream interrupted. Reconnecting in 3s..." -ForegroundColor Yellow
        }
        Start-Sleep -Seconds 3
    }
} finally {
    $mutex.ReleaseMutex() | Out-Null
    $mutex.Dispose()
}
