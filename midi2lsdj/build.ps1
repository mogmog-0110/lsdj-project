# Build midi2lsdj using VS 2022's bundled CMake + Ninja + MSVC.
#
# Usage:
#   .\build.ps1                  # configure (if needed) + build Release
#   .\build.ps1 -Reconfigure     # force re-configure
#   .\build.ps1 -Clean           # nuke build/ first
#   .\build.ps1 -BuildType Debug # Debug build

param(
    [ValidateSet('Release','Debug','RelWithDebInfo')]
    [string]$BuildType = 'Release',
    [switch]$Reconfigure,
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$ScriptRoot = Split-Path -Parent $PSCommandPath
Set-Location $ScriptRoot

Write-Host "BuildType='$BuildType' (length=$($BuildType.Length))"

$VsPath   = 'C:\Program Files\Microsoft Visual Studio\2022\Community'
$Launcher = Join-Path $VsPath 'Common7\Tools\Launch-VsDevShell.ps1'
if (-not (Test-Path $Launcher)) { throw "Launch-VsDevShell.ps1 not found at $Launcher" }

# Initialize VS dev environment (cl.exe, cmake.exe, ninja.exe on PATH).
& $Launcher -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
Set-Location $ScriptRoot

if ($Clean -and (Test-Path build)) {
    Write-Host "removing build/"
    Remove-Item -Recurse -Force build
}

if ($Reconfigure -or $Clean -or -not (Test-Path build/CMakeCache.txt)) {
    $arg = "-DCMAKE_BUILD_TYPE=$BuildType"
    Write-Host "configuring with: cmake -S . -B build -G Ninja $arg"
    cmake -S . -B build -G Ninja $arg
    if ($LASTEXITCODE -ne 0) { throw "cmake configure failed" }
}

Write-Host "building ($BuildType)..."
cmake --build build
if ($LASTEXITCODE -ne 0) { throw "cmake build failed" }

$exe = Join-Path $ScriptRoot 'build\bin\midi2lsdj.exe'
if (Test-Path $exe) {
    Write-Host "OK -> $exe"
} else {
    Write-Warning "build claimed success but $exe missing"
}
