# Configures, builds and tests from any PowerShell window: finds Visual Studio by itself.
#   ./tools/build.ps1            release build
#   ./tools/build.ps1 debug      debug build
#   -Disc <image>                also makes the game, from your disc image; remembered next time
#   -NoTests                     does not run the tests
#   -Target <name>               only makes that program
#   -NoConfigure                 it is already configured: CMake only looks at it again if it has changed
param(
    [ValidateSet('release', 'debug')][string]$Preset = 'release',
    [string]$Disc,
    [switch]$NoTests,
    [string]$Target,
    [switch]$NoConfigure
)
$ErrorActionPreference = 'Stop'

# Pick up tools installed after this window was opened.
$env:Path = @($env:Path,
    [Environment]::GetEnvironmentVariable('Path', 'Machine'),
    [Environment]::GetEnvironmentVariable('Path', 'User')) -join ';'

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $installer = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer'
    $vswhere = Join-Path $installer 'vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'Visual Studio Build Tools (C++) are not installed.' }
    $vs = & $vswhere -products * -latest -property installationPath `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64
    if (-not $vs) { throw 'Visual Studio is installed without the C++ tools.' }
    $env:Path += ";$installer"
    # Import the compiler's environment into this session.
    cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] }
    }
}

$configure = @('cmake', '--preset', $Preset)
if ($Disc) { $configure += "-DPURPLE_DISC=$((Resolve-Path -LiteralPath $Disc).Path.Replace('\', '/'))" }
$build = @('cmake', '--build', '--preset', $Preset)
if ($Target) { $build += @('--target', $Target) }
$steps = @()
if (-not $NoConfigure) { $steps += , $configure }
$steps += , $build
if (-not $NoTests) { $steps += , @('ctest', '--preset', $Preset) }

Push-Location (Split-Path $PSScriptRoot)
try {
    foreach ($step in $steps) {
        & $step[0] $step[1..($step.Count - 1)]
        if ($LASTEXITCODE -ne 0) { throw "$($step -join ' ') failed" }
    }
} finally {
    Pop-Location
}
