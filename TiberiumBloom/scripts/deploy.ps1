# Copies the built mod and map to the game's local folders. Never touches the Steam install or Workshop.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (Get-Process ClientG, InstanceServerG -EA 0) { throw 'Close the game first: it keeps the mod DLLs open.' }
foreach ($f in 'TiberianDawn.dll', 'BloomHud.dll') { if (-not (Test-Path "$root\build\Release\$f")) { throw "Build $f first (scripts\build.ps1, scripts\build_hud.ps1)." } }
& python (Join-Path $PSScriptRoot 'make_icons.py'); if ($LASTEXITCODE) { throw 'make_icons failed' }
& python (Join-Path $root 'tools\mapgen\make_map.py'); if ($LASTEXITCODE) { throw 'make_map failed' }
$docs = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'CnCRemastered'
$dest = Join-Path $docs 'Mods\Tiberian_Dawn\TiberiumBloom'
if (Test-Path "$dest\Data\HUD") { Remove-Item -Recurse -Force "$dest\Data\HUD" }
New-Item -ItemType Directory -Force "$dest\Data\HUD" | Out-Null
Copy-Item -Force "$root\mod\ccmod.json" $dest
Copy-Item -Force "$root\build\Release\TiberianDawn.dll", "$root\build\Release\BloomHud.dll" "$dest\Data"
Copy-Item -Force "$root\build\mod\HUD\*.BMP" "$dest\Data\HUD"
$maps = Join-Path $docs 'Local_Custom_Maps\Tiberian_Dawn'
New-Item -ItemType Directory -Force $maps | Out-Null
Remove-Item -Force -EA 0 "$maps\TiberiumBloomTest.*"		# the stand-in from before the real map
Get-ChildItem "$root\build\map" -File -Filter 'TiberiumBloom.*' | Where-Object Extension -in '.ini', '.bin', '.tga', '.json' | Copy-Item -Destination $maps -Force
Get-ChildItem $dest, $maps -Recurse -File | Measure-Object | Select-Object Count
Get-ChildItem $maps | Select-Object Name, Length
