# Builds build\Release\AntpocHud.dll and build\hudpreview.exe.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
$env:HROOT = $root
$env:HVARS = "$vs\VC\Auxiliary\Build\vcvarsall.bat"
New-Item -ItemType Directory -Force "$root\build\Release", "$root\build\hudobj" | Out-Null
@'
@call "%HVARS%" x86 >nul 2>nul
@cd /d "%HROOT%\build\hudobj"
@cl /nologo /EHsc /MT /O2 /W3 /wd4996 /LD /Fe..\Release\AntpocHud.dll ..\..\src\hud\hud.cpp user32.lib gdi32.lib || exit /b 1
@cl /nologo /EHsc /MT /O2 /W3 /wd4996 /Fe..\hudpreview.exe ..\..\tools\harness\hudpreview.cpp || exit /b 1
'@ | Set-Content "$root\build\mkhud.cmd"
Push-Location "$root\build"
try { cmd /d /c .\mkhud.cmd; if ($LASTEXITCODE) { throw 'hud build failed' } } finally { Pop-Location }
