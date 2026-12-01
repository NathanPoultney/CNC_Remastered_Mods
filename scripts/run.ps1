# Runs the headless harness: run.ps1 [-Dll path] [-Dir mapdir] [-Map name] [-- extra harness args]
param([string]$Dll, [string]$Dir, [string]$Map = 'MAPDATA', [Parameter(ValueFromRemainingArguments)]$Rest)
$root = Split-Path $PSScriptRoot
if (-not $Dll) { $Dll = "$root\build\Release\RedAlert.dll" }
if (-not $Dir) { $Dir = '..\testmaps\' }
New-Item -ItemType Directory -Force "$root\build\run" | Out-Null
Push-Location "$root\build\run"
try { & ..\harness.exe --dll $Dll --data 'D:\SteamLibrary\steamapps\common\CnCRemastered\Data\CNCDATA\RED_ALERT\AFTERMATH\' --dir $Dir --map $Map @Rest; exit $LASTEXITCODE } finally { Pop-Location }
