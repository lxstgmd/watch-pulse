param(
    [int]$Bpm = 0,
    [switch]$Demo,
    [string]$OutFile = "C:\Program Files (x86)\Steam\steamapps\common\Geometry Dash\geode\config\doggie.watch-pulse\bpm.txt"
)

$dir = Split-Path -Parent $OutFile
if (-not (Test-Path $dir)) {
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
}

if ($Demo) {
    Write-Host "Running Watch Pulse demo -> $OutFile (Ctrl+C to stop)"
    $values = @(58, 65, 70, 74, 78, 85, 92, 99, 108, 122, 138, 145, 118, 94, 75, 62)
    $i = 0
    while ($true) {
        $v = $values[$i % $values.Count]
        Set-Content -Path $OutFile -Value "$v" -NoNewline -Encoding ASCII
        Write-Host ("[{0:HH:mm:ss}] BPM = {1}" -f (Get-Date), $v)
        $i++
        Start-Sleep -Milliseconds 1000
    }
} elseif ($Bpm -gt 0) {
    Set-Content -Path $OutFile -Value "$Bpm" -NoNewline -Encoding ASCII
    Write-Host "Wrote BPM=$Bpm to $OutFile"
} else {
    Write-Host "Usage:"
    Write-Host "  .\test_pulse.ps1 -Demo          # cycles 58..145 BPM to test colors"
    Write-Host "  .\test_pulse.ps1 -Bpm 95        # writes a single BPM value"
}
