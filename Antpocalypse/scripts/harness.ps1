# Builds build\harness.exe (32-bit headless test driver).
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
$env:HROOT = $root
$env:HVARS = "$vs\VC\Auxiliary\Build\vcvarsall.bat"
# The project path contains '&', so cmd only ever sees it through quoted variables.
$bat = Join-Path $root 'build\mkharness.cmd'
@'
@call "%HVARS%" x86 >nul
@cd /d "%HROOT%\build"
@cl /nologo /EHsc /MT /Od /Zi /W2 /wd4996 /DWINDOWS_IGNORE_PACKING_MISMATCH /Feharness.exe /Foharness.obj /Fdharness.pdb ..\tools\harness\harness.cpp /link /LARGEADDRESSAWARE:NO
'@ | Set-Content $bat
Push-Location (Join-Path $root 'build')
try { cmd /d /c .\mkharness.cmd; if ($LASTEXITCODE) { throw 'harness build failed' } } finally { Pop-Location }
