Dim fso, scriptDir, bridgePath, shell
Set fso = CreateObject("Scripting.FileSystemObject")
scriptDir = fso.GetParentFolderName(WScript.ScriptFullName)
bridgePath = fso.BuildPath(scriptDir, "tools\watch_pulse_bridge.ps1")
Set shell = CreateObject("WScript.Shell")
shell.Run "powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File """ & bridgePath & """ -Quiet", 0, False
