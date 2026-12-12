param([ValidateSet('Release','Debug')][string]$Config = 'Release', [switch]$Test, [switch]$Small, [switch]$AimLog)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$msb = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
$name = if ($Test) { "$Config-Test" } else { $Config }   # -Test adds the harness console export
$defs = if ($Test) { 'OPS_TEST' } else { 'OPS' }
# -AimLog writes the aiming numbers to a file while playing, to track down a wrong aim; never for release.
$log = if ($AimLog) { 'OPS_AIMLOG' } else { 'OPS_NONE' }
if ($AimLog) { $name = "AimLog-$name" }
# Maps are up to 128 by 128 (OPS_MEGA). -Small builds the stock 64 by 64 engine instead, which reads the game's own maps.
$extra = if ($Small) { 'OPS_NONE' } else { 'OPS_MEGA' }
if ($Small) { $name = "Small-$name" }
$out = Join-Path $root "build\$name"
# Forward slashes + trailing slash: a trailing backslash would escape the closing quote.
$outArg = ($out -replace '\\','/') + '/'
& $msb "$root\src\TIBERIANDAWN\TiberianDawn.vcxproj" /m /nologo /v:minimal "/p:Configuration=$Config" /p:Platform=Win32 "/p:OutDir=$outArg" "/p:IntDir=$($outArg)obj/" /p:TargetName=TiberianDawn /p:OpsDefines=$defs /p:OpsExtra=$extra /p:OpsLog=$log
if ($LASTEXITCODE) { throw "build failed ($LASTEXITCODE)" }
Get-Item "$out\TiberianDawn.dll" | Select-Object Length, LastWriteTime, FullName
