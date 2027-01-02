# Makes assets/icon.ico, and a large assets/icon.png for Discord, from assets/icon.svg, with what Windows already has. Only needed when the drawing changes:
#   powershell -ExecutionPolicy Bypass -File tools\icon\make_icon.ps1
# It understands paths with a colour and nothing else, in a square of 256.
param([string]$Svg = "$PSScriptRoot\..\..\assets\icon.svg", [string]$Ico = "$PSScriptRoot\..\..\assets\icon.ico", [string]$Pictures,
      [string]$Large = "$PSScriptRoot\..\..\assets\icon.png")
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName PresentationCore, WindowsBase

$drawing = New-Object Windows.Media.DrawingGroup
foreach ($path in ([xml](Get-Content -Raw $Svg)).svg.path) {
    $brush = New-Object Windows.Media.SolidColorBrush ([Windows.Media.ColorConverter]::ConvertFromString($path.fill))
    $shape = [Windows.Media.Geometry]::Parse($path.d)
    $drawing.Children.Add((New-Object Windows.Media.GeometryDrawing $brush, $null, $shape))
}

# Each size is drawn on its own, so that the small ones are sharp.
$sizes = 16, 20, 24, 32, 40, 48, 64, 128, 256
function New-Png([int]$size, [double]$margin) {
    $visual = New-Object Windows.Media.DrawingVisual
    $context = $visual.RenderOpen()
    $context.PushTransform((New-Object Windows.Media.TranslateTransform ($size * $margin), ($size * $margin)))
    $scale = $size * (1 - 2 * $margin) / 256
    $context.PushTransform((New-Object Windows.Media.ScaleTransform $scale, $scale))
    $context.DrawDrawing($drawing)
    $context.Close()
    $bitmap = New-Object Windows.Media.Imaging.RenderTargetBitmap $size, $size, 96, 96, ([Windows.Media.PixelFormats]::Pbgra32)
    $bitmap.Render($visual)
    $encoder = New-Object Windows.Media.Imaging.PngBitmapEncoder
    $encoder.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($bitmap))
    $stream = New-Object IO.MemoryStream
    $encoder.Save($stream)
    , $stream.ToArray()
}
$pngs = foreach ($size in $sizes) { , (New-Png $size 0) }
if ($Pictures) {
    for ($i = 0; $i -lt $sizes.Count; ++$i) {
        [IO.File]::WriteAllBytes((Join-Path $Pictures "icon_$($sizes[$i]).png"), $pngs[$i])
    }
}

# A list of the pictures, and then the pictures.
$file = New-Object IO.MemoryStream
$writer = New-Object IO.BinaryWriter $file
foreach ($number in 0, 1, $sizes.Count) { $writer.Write([uint16]$number) }
$at = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; ++$i) {
    $side = [byte]($sizes[$i] % 256)  # 0 means 256
    foreach ($byte in $side, $side, 0, 0) { $writer.Write([byte]$byte) }
    foreach ($number in 1, 32) { $writer.Write([uint16]$number) }
    foreach ($number in $pngs[$i].Length, $at) { $writer.Write([uint32]$number) }
    $at += $pngs[$i].Length
}
foreach ($png in $pngs) { $writer.Write([byte[]]$png) }
$paths = $ExecutionContext.SessionState.Path
[IO.File]::WriteAllBytes($paths.GetUnresolvedProviderPathFromPSPath($Ico), $file.ToArray())
# Discord cuts its corners.
[IO.File]::WriteAllBytes($paths.GetUnresolvedProviderPathFromPSPath($Large), (New-Png 1024 0.12))
"$($sizes.Count) sizes, $($file.Length) bytes"
