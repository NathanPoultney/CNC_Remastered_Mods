# Copies the built mod (and map, if built) to the game's local folders. Never touches the Steam install or Workshop.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (Get-Process ClientG, InstanceServerG -EA 0) { throw 'Close the game first: it keeps the mod DLLs open.' }
$docs = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'CnCRemastered'
$dest = Join-Path $docs 'Mods\Red_Alert\Antpocalypse'
& python (Join-Path $PSScriptRoot 'make_mod.py'); if ($LASTEXITCODE) { throw 'make_mod failed' }
New-Item -ItemType Directory -Force $dest | Out-Null
Copy-Item -Recurse -Force "$root\build\mod\Antpocalypse\*" $dest
$maps = Join-Path $docs 'Local_Custom_Maps\Red_Alert'
Get-ChildItem "$root\build\map" -File -EA 0 | Where-Object Extension -in '.mpr', '.tga', '.json' | Copy-Item -Destination $maps -Force
Get-ChildItem $dest -Recurse -File | Select-Object Length, FullName
