$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC x64 tools not found' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    New-Item -ItemType Directory -Force temp | Out-Null
    cmd.exe /d /c "call `"$vcvars`" && cl /nologo /std:c17 /W4 /WX /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /Isrc /external:I..\routine\src /external:W0 tests\cleanup.c /Fotemp\cleanup-test.obj /Fetemp\cleanup-test.exe"
    if ($LASTEXITCODE) { throw 'Test compilation failed' }
    & .\temp\cleanup-test.exe
    if ($LASTEXITCODE) { throw 'Cleanup tests failed' }
} finally {
    Pop-Location
}
