# Installs the game from your disc image, the first time, and starts it. play.cmd calls this.
#   ./tools/play.ps1 "path\to\your image.ciso"     the first time, or to change the image
#   ./tools/play.ps1                               after that
# Options for the game can go at the end, such as --limit 60
param([string]$Disc, [Parameter(ValueFromRemainingArguments)][string[]]$Options)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'install-tools.ps1')
$root = Split-Path $PSScriptRoot
$cache = Join-Path $root 'build\release\CMakeCache.txt'
$game = Join-Path $root 'build\release\src\app\purple-dragon-recomp.exe'
if ($Disc -like '--*') {
    $Options = @($Disc) + $Options
    $Disc = ''
}

if (-not $Disc -and (Test-Path $cache)) {
    $line = Select-String -LiteralPath $cache -Pattern '^PURPLE_DISC:FILEPATH=(.+)$'
    if ($line) { $Disc = $line.Matches[0].Groups[1].Value }
}
if (-not $Disc) {
    throw 'Drag your disc image (.ciso, .iso or .gcm) onto play.cmd, or give its path.'
}
if (-not (Test-Path -LiteralPath $Disc)) { throw "There is no file $Disc" }
$Disc = (Resolve-Path -LiteralPath $Disc).Path

if (-not (Test-Path $game)) {
    Write-Host @'
Installing Purple Dragon Recomp from your disc. This is only the first time:

  1. What is missing in this PC to build it. It will ask you before.
  2. The game: it downloads 100 MB (SDL3, AMD FSR, Real-ESRGAN and HDcube) and compiles it.
  3. All its textures and videos in HD, with all the power of your PC.

It needs 4 GB free, and more if there is something to install in the first step.
'@
}
Install-MissingTools

Write-Host "`nBuilding the game..." -ForegroundColor Cyan
& (Join-Path $PSScriptRoot 'build.ps1') -Disc $Disc -NoTests

# The textures and videos go with the saved games. Only what is missing is made, and if it cannot be, the game has its
# own.
$place = @()
$at = [array]::IndexOf([string[]]@($Options), '--saves')
if ($at -ge 0) { $place = $Options[$at..($at + 1)] }
Write-Host "`nHD textures and videos..." -ForegroundColor Cyan
& $game $Disc --prepare @place

& $game $Disc @Options
