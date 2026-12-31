$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC x64 tools not found' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
Push-Location (Join-Path $PSScriptRoot '..')
try {
    New-Item -ItemType Directory -Force temp | Out-Null
    $build = 'temp\tests-' + [guid]::NewGuid().ToString('N')
    New-Item -ItemType Directory $build | Out-Null
    $flags = "/nologo /std:clatest /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DAPP_NO_APPDATA /Isrc /external:I..\routine\src /external:W0 /Fo$build\"
    $commands = @(
        "call `"$vcvars`""
        "rc /nologo /i src /i ..\routine\src /fo $build\app.res src\resource.rc"
        "cl $flags /c /W3 ..\routine\src\rapp.c ..\routine\src\routine.c"
        "cl $flags /W4 /WX tests\cleanup.c src\activity.c src\exclusions.c src\overview.c src\memory_info.c src\regions.c src\scheduler.c src\tray_icon.c $build\rapp.obj $build\routine.obj $build\app.res /Fe$build\cleanup-test.exe /link /manifest:no user32.lib advapi32.lib shell32.lib gdi32.lib ole32.lib oleaut32.lib comdlg32.lib uuid.lib"
    )
    cmd.exe /d /c ($commands -join ' && ')
    if ($LASTEXITCODE) { throw 'Test compilation failed' }
    & ".\$build\cleanup-test.exe"
    if ($LASTEXITCODE) { throw 'Cleanup tests failed' }
    & ".\$build\cleanup-test.exe" --reload
    if ($LASTEXITCODE) { throw 'Region profiles did not persist across processes' }
} finally {
    if ($build -and (Test-Path $build)) { Remove-Item -LiteralPath $build -Recurse -Force }
    Pop-Location
}
