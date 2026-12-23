@echo off
powershell -NoProfile -ExecutionPolicy Bypass -Command "Get-CimInstance Win32_Process | Where-Object { ($_.ProcessId -ne $PID -and $_.CommandLine -like '*-File*watch_pulse_bridge.ps1*') -or ($_.Name -eq 'adb.exe' -and $_.CommandLine -like '*WearSportData*') } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }; Write-Host 'Watch Pulse Bridge stopped.'"
pause
