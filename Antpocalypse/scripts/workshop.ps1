# Gets the mod ready for the Steam Workshop. Uploads nothing.
#   workshop.ps1                                       build\workshop only
#   workshop.ps1 -Uploader <folder> [-MapUrl <link>]   also fills in the item made with the uploader's Create Item button
param([string]$Uploader, [string]$MapUrl, [string]$Item = 'Antpocalypse')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
& python (Join-Path $PSScriptRoot 'make_mod.py'); if ($LASTEXITCODE) { throw 'make_mod failed' }
$out = "$root\build\workshop"
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
New-Item -ItemType Directory -Force "$out\$Item" | Out-Null
Copy-Item -Recurse "$root\build\mod\Antpocalypse" "$out\$Item\Antpocalypse"
if (Get-ChildItem $out -Recurse -Filter *.pdb) { throw 'debug files in the package' }
Copy-Item "$root\workshop\preview.png" "$out\$($Item)Preview.png"
Copy-Item "$root\workshop\map.txt" "$out\map description.txt"
$text = (Get-Content -Raw "$root\workshop\mod.txt").Replace("`r", '')
$map = if ($MapUrl) { "`n[b]You also need the map: $MapUrl[/b]`n" } else { '' }
$text = $text.Replace("{MAP}`n", "$map`n")
$text | Set-Content -NoNewline "$out\mod description.txt"
if (-not $Uploader) { Write-Output "Built $out"; return }

$content = Join-Path $Uploader 'WorkshopContent'
$file = "$content\$Item.workshop.json"
if (-not (Test-Path $file)) { throw "No $file. Use Create Item in the uploader first, with the name $Item." }
$json = Get-Content -Raw $file | ConvertFrom-Json
if (-not $json.publishedfileid) { throw 'The item has no ID yet: Create Item did not finish.' }
$new = [ordered]@{
    publishedfileid = "$($json.publishedfileid)"; contentfolder = $Item; previewfile = "$($Item)Preview.png"; visibility = $json.visibility
    title = 'Antpocalypse: Endless Survival'; description = $text; metadata = ''; tags = @('RedAlertMod')
}
if (Test-Path "$content\$Item\Antpocalypse") { Remove-Item -Recurse -Force "$content\$Item\Antpocalypse" }
New-Item -ItemType Directory -Force "$content\$Item" | Out-Null
Copy-Item -Recurse "$out\$Item\Antpocalypse" "$content\$Item\Antpocalypse"
Copy-Item -Force "$out\$($Item)Preview.png" $content
$new | ConvertTo-Json | Set-Content $file
Copy-Item -Force $file "$content\$Item"
Write-Output "Item $($json.publishedfileid) is ready. Open the uploader, select $Item and press Submit."
