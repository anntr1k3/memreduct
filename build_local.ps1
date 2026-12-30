param(
    [ValidateSet('Release', 'Debug')]
    [string]$Configuration = 'Release',
    [ValidateSet('x64', 'ARM64', 'Win32')]
    [string]$Platform = 'x64'
)

$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "vswhere.exe not found at $vswhere. Install Visual Studio Build Tools with C++ workload."
}

$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) {
    throw "No Visual Studio installation with C++ build tools found."
}

$vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvarsall.bat'
$toolset = if ($vsPath -match '\\18\\') { 'v145' } else { 'v143' }
$arch = switch ($Platform) {
    'x64'   { 'x64' }
    'ARM64' { 'amd64_arm64' }
    'Win32' { 'x86' }
}

Write-Host "Using VS: $vsPath (Toolset: $toolset, Arch: $arch)"
$slnDir = $PSScriptRoot

cmd.exe /c "`"$vcvars`" $arch && cd /d `"$slnDir`" && msbuild memreduct.sln /p:Configuration=$Configuration /p:Platform=$Platform /p:PlatformToolset=$toolset /m /verbosity:minimal"
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

Write-Host "Build succeeded: $Configuration|$Platform"
