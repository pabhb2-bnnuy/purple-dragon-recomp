# Makes the game from your disc image and starts it. play.cmd calls this.
#   ./tools/play.ps1 "path\to\your image.ciso"     the first time, or to change the image
#   ./tools/play.ps1                               after that
# Options for the game can go at the end, such as --limit 60
param([string]$Disc, [Parameter(ValueFromRemainingArguments)][string[]]$Options)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$cache = Join-Path $root 'build\release\CMakeCache.txt'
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

Write-Host 'Making the game from your disc. The first time takes a few minutes.'
& (Join-Path $PSScriptRoot 'build.ps1') -Disc $Disc -NoTests
& (Join-Path $root 'build\release\src\app\purple-dragon-recomp.exe') $Disc @Options
