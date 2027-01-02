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

$last = ''  # the disc of the last time
if (Test-Path $cache) {
    $line = Select-String -LiteralPath $cache -Pattern '^PURPLE_DISC:FILEPATH=(.+)$'
    if ($line) { $last = $line.Matches[0].Groups[1].Value }
}
if (-not $Disc) { $Disc = $last }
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
  3. All its textures and videos in HD, with all the power of your PC, while the game is compiled.

It needs 4 GB free, and more if there is something to install in the first step.
'@
}
Install-MissingTools

# First the small program that makes the HD textures and videos. That is the longest part, and it is for the graphics
# card, so the rest of the game is built meanwhile.
Write-Host "`nBuilding..." -ForegroundColor Cyan
$build = Join-Path $PSScriptRoot 'build.ps1'
$is_ready = $last.Replace('/', '\') -eq $Disc -and (Test-Path (Join-Path $root 'build\release\build.ninja'))
& $build -Disc $Disc -NoTests -Target purple-hd-maker -NoConfigure:$is_ready
$log = Join-Path $root 'build\release\build-log.txt'
$words = "-NoProfile -ExecutionPolicy Bypass -File `"$build`" -NoTests -NoConfigure"
$building = Start-Process powershell -ArgumentList $words -NoNewWindow -PassThru -RedirectStandardOutput $log `
    -RedirectStandardError "$log.errors"
$null = $building.Handle  # without this, its exit code is not kept
try { $building.PriorityClass = 'BelowNormal' } catch { }  # it may have ended already

# The textures and videos go with the saved games. Only what is missing is made, and if it cannot be, the game has its
# own.
try {
    $place = @()
    $at = [array]::IndexOf([string[]]@($Options), '--saves')
    if ($at -ge 0) { $place = $Options[$at..($at + 1)] }
    Write-Host "`nHD textures and videos, while the game is compiled..." -ForegroundColor Cyan
    & (Join-Path $root 'build\release\src\hd\purple-hd-maker.exe') $Disc @place

    while (-not $building.WaitForExit(500)) {
        $line = Get-Content -LiteralPath $log -Tail 1
        if ($line -match '^\[(\d+)/(\d+)\]') {
            Write-Host -NoNewline "`r  The game: $($Matches[1]) of $($Matches[2]) files  "
        }
    }
} finally {
    if (-not $building.HasExited) { & taskkill /PID $building.Id /T /F | Out-Null }
}
if ($building.ExitCode -ne 0) {
    Get-Content -LiteralPath $log, "$log.errors" | Select-Object -Last 40 | Out-Host
    throw "The game could not be built. All that was said is in $log"
}
Write-Host "`r  The game: ready                 "

& $game $Disc @Options
