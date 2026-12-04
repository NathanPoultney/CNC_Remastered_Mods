param([ValidateSet('Release','Debug')][string]$Config = 'Release', [switch]$Test)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$msb = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
$name = if ($Test) { "$Config-Test" } else { $Config }   # -Test adds the harness console export
$defs = if ($Test) { 'BLOOM_TEST' } else { 'BLOOM' }
$out = Join-Path $root "build\$name"
# Forward slashes + trailing slash: a trailing backslash would escape the closing quote.
$outArg = ($out -replace '\\','/') + '/'
& $msb "$root\src\TIBERIANDAWN\TiberianDawn.vcxproj" /m /nologo /v:minimal "/p:Configuration=$Config" /p:Platform=Win32 "/p:OutDir=$outArg" "/p:IntDir=$($outArg)obj/" /p:TargetName=TiberianDawn /p:BloomDefines=$defs
if ($LASTEXITCODE) { throw "build failed ($LASTEXITCODE)" }
Get-Item "$out\TiberianDawn.dll" | Select-Object Length, LastWriteTime, FullName
