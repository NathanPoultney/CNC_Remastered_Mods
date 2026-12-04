# Copies the 128 by 128 test build and its test map to the game's local folders, as a mod of its own
# (Mods\Tiberian_Dawn\CommandoOps_MegaTest), so the main mod is left as it is. Never touches the Steam install or Workshop.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (Get-Process ClientG, InstanceServerG -EA 0) { throw 'Close the game first: it keeps the mod DLLs open.' }
foreach ($f in "$root\build\Mega-Release\TiberianDawn.dll", "$root\build\Release\OpsHud.dll") { if (-not (Test-Path $f)) { throw "Build $f first (scripts\build.ps1 -Mega, scripts\build_hud.ps1)." } }
& python (Join-Path $root 'tools\mapgen\make_mega_test.py'); if ($LASTEXITCODE) { throw 'make_mega_test.py failed' }
$docs = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'CnCRemastered'
$dest = Join-Path $docs 'Mods\Tiberian_Dawn\CommandoOps_MegaTest'
New-Item -ItemType Directory -Force "$dest\Data" | Out-Null
Copy-Item -Force "$root\mod\mega\ccmod.json" $dest
Copy-Item -Force "$root\build\Mega-Release\TiberianDawn.dll", "$root\build\Release\OpsHud.dll" "$dest\Data"
$maps = Join-Path $docs 'Local_Custom_Maps\Tiberian_Dawn'
New-Item -ItemType Directory -Force $maps | Out-Null
Get-ChildItem "$root\build\map" -File -Filter 'MegaTest.*' | Where-Object Extension -in '.ini', '.bin', '.tga', '.json' | Copy-Item -Destination $maps -Force
Get-ChildItem $dest -Recurse -File | Select-Object FullName, Length
Get-ChildItem $maps -Filter 'MegaTest.*' | Select-Object Name, Length
