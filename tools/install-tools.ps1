# Installs what is needed to make the game and is missing in this PC, with winget, which is part of Windows. Says what
# it is, where it comes from and how much it takes, and asks before. play.ps1 calls this.
$ErrorActionPreference = 'Stop'

# Tools installed after this window was opened are not in its path yet.
function Update-Path {
    $env:Path = (@($env:Path -split ';') + @('Machine', 'User' | ForEach-Object {
        [Environment]::GetEnvironmentVariable('Path', $_) -split ';' }) | Where-Object { $_ } |
        Select-Object -Unique) -join ';'
}

function Test-Version([string]$Program, [version]$AtLeast) {
    $found = Get-Command $Program -CommandType Application -ErrorAction SilentlyContinue |
        # Windows has a false Python, which only opens its shop.
        Where-Object { $_.Source -notlike '*\Microsoft\WindowsApps\*' } | Select-Object -First 1
    if (-not $found) { return $false }
    $text = & $found.Source --version | Select-Object -First 1
    return "$text" -match '(\d+\.\d+(\.\d+)?)' -and [version]$Matches[1] -ge $AtLeast
}

function Test-Compiler {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { return $false }
    $vs = & $vswhere -products * -latest -property installationPath `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64
    $shaders = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin\*\x64\dxc.exe'
    return [bool]$vs -and (Test-Path $shaders)
}

$tools = @(
    @{ Id = 'Python.Python.3.13'; Name = 'Python 3'; Size = '30 MB'; License = 'free (PSF)'
       Why = 'translates the program of your disc'; Test = { Test-Version python 3.8 } }
    @{ Id = 'Kitware.CMake'; Name = 'CMake'; Size = '57 MB'; License = 'free (BSD)'
       Why = 'directs the building'; Test = { Test-Version cmake 3.25 } }
    @{ Id = 'Ninja-build.Ninja'; Name = 'Ninja'; Size = '1 MB'; License = 'free (Apache)'
       Why = 'builds many things at once'; Test = { Test-Version ninja 1.10 } }
    @{ Id = 'Microsoft.VisualStudio.2022.BuildTools'; Name = 'Visual Studio 2022 Build Tools, with the Windows SDK'
       Size = 'about 5 GB on the disk'; License = 'of Microsoft: https://visualstudio.microsoft.com/license-terms'
       Why = 'the compiler. Windows will ask for permission'; Test = { Test-Compiler }
       # Also when it is there without the C++ part: then it is added.
       Extra = '--passive --wait --norestart --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 ' +
               '--add Microsoft.VisualStudio.Component.Windows11SDK.26100' }
)

function Get-MissingTools { $tools | Where-Object { -not (& $_.Test) } }

function Install-Tool($Tool) {
    $words = @('install', '--id', $Tool.Id, '--exact', '--source', 'winget', '--accept-package-agreements',
        '--accept-source-agreements')
    if ($Tool.Extra) { $words += @('--force', '--override', $Tool.Extra) }
    & winget @words | Out-Host
}

function Install-MissingTools {
    Update-Path
    $missing = @(Get-MissingTools)
    if (-not $missing) { return }
    Write-Host "`nTo make the game, this PC needs:`n"
    foreach ($tool in $missing) {
        Write-Host "  $($tool.Name)" -ForegroundColor Cyan
        Write-Host "    $($tool.Why). $($tool.Size). License: $($tool.License)"
    }
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        throw 'This Windows does not have winget to install them. Get "App Installer" from the Microsoft Store, or install them yourself.'
    }
    Write-Host "`nwinget, from Microsoft, will download them from their makers. Saying yes accepts their licenses."
    if ((Read-Host 'Install them now? (y/n)') -notmatch '^\s*[yYsS]') { throw 'Nothing was installed.' }
    foreach ($tool in $missing) {
        Write-Host "`nInstalling $($tool.Name)..." -ForegroundColor Cyan
        Install-Tool $tool
    }
    Update-Path
    $still = @(Get-MissingTools | ForEach-Object { $_.Name })
    if ($still) { throw "Could not install: $($still -join ', '). Restart the PC and try again, or install it yourself." }
}
