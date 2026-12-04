# Runs the headless harness: run.ps1 [-Dll path] [-Dir mapdir] [-Map name] [-- extra harness args]
param([string]$Dll, [string]$Dir, [string]$Map = 'MAPDATA', [Parameter(ValueFromRemainingArguments)]$Rest)
$root = Split-Path $PSScriptRoot
if (-not $Dll) { $Dll = "$root\build\Release\TiberianDawn.dll" }
if (-not $Dir) { $Dir = '..\testmaps\' }
New-Item -ItemType Directory -Force "$root\build\run" | Out-Null
# The game refuses to start without its config file in the working folder.
$game = 'D:\SteamLibrary\steamapps\common\CnCRemastered'
foreach ($f in 'CONQUER.INI', 'TEMP_VTX.PAL') { if (-not (Test-Path "$root\build\run\$f")) { Copy-Item "$game\$f" "$root\build\run\" } }
Push-Location "$root\build\run"
try { & ..\harness.exe --dll $Dll --data 'D:\SteamLibrary\steamapps\common\CnCRemastered\Data\CNCDATA\TIBERIAN_DAWN\CD1\' --dir $Dir --map $Map @Rest; exit $LASTEXITCODE } finally { Pop-Location }
