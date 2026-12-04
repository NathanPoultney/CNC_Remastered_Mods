# Copies the built mod, the test map and the war map to the game's local folders. Never touches the Steam install or Workshop.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (Get-Process ClientG, InstanceServerG -EA 0) { throw 'Close the game first: it keeps the mod DLLs open.' }
foreach ($f in 'TiberianDawn.dll', 'OpsHud.dll') { if (-not (Test-Path "$root\build\Release\$f")) { throw "Build $f first (scripts\build.ps1, scripts\build_hud.ps1)." } }
foreach ($gen in 'make_map.py', 'make_war_map.py') { & python (Join-Path $root "tools\mapgen\$gen"); if ($LASTEXITCODE) { throw "$gen failed" } }
$docs = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'CnCRemastered'
$dest = Join-Path $docs 'Mods\Tiberian_Dawn\CommandoOps'
New-Item -ItemType Directory -Force "$dest\Data" | Out-Null
Copy-Item -Force "$root\mod\ccmod.json" $dest
Copy-Item -Force "$root\build\Release\TiberianDawn.dll", "$root\build\Release\OpsHud.dll" "$dest\Data"
$maps = Join-Path $docs 'Local_Custom_Maps\Tiberian_Dawn'
New-Item -ItemType Directory -Force $maps | Out-Null
foreach ($m in 'CommandoOps', 'Mercenary') { Get-ChildItem "$root\build\map" -File -Filter "$m.*" | Where-Object Extension -in '.ini', '.bin', '.tga', '.json' | Copy-Item -Destination $maps -Force }
Get-ChildItem $dest -Recurse -File | Select-Object FullName, Length
Get-ChildItem $maps | Where-Object { $_.BaseName -in 'CommandoOps', 'Mercenary' } | Select-Object Name, Length
