param([ValidateSet('Release','Debug')][string]$Config = 'Release')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$msb = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
$out = Join-Path $root "build\$Config"
# Forward slashes + trailing slash: a trailing backslash would escape the closing quote.
$outArg = ($out -replace '\\','/') + '/'
& $msb "$root\src\REDALERT\RedAlert.vcxproj" /m /nologo /v:minimal "/p:Configuration=$Config" /p:Platform=Win32 "/p:OutDir=$outArg" "/p:IntDir=$($outArg)obj/" /p:TargetName=RedAlert
if ($LASTEXITCODE) { throw "build failed ($LASTEXITCODE)" }
Get-Item "$out\RedAlert.dll" | Select-Object Length, LastWriteTime, FullName
