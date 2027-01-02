# Makes assets/icon.ico from assets/icon.svg, with what Windows already has. Only needed when the drawing changes:
#   powershell -ExecutionPolicy Bypass -File tools\icon\make_icon.ps1
# It understands paths with a colour and nothing else, in a square of 256.
param([string]$Svg = "$PSScriptRoot\..\..\assets\icon.svg", [string]$Ico = "$PSScriptRoot\..\..\assets\icon.ico", [string]$Pictures)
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
$pngs = foreach ($size in $sizes) {
    $visual = New-Object Windows.Media.DrawingVisual
    $context = $visual.RenderOpen()
    $context.PushTransform((New-Object Windows.Media.ScaleTransform ($size / 256), ($size / 256)))
    $context.DrawDrawing($drawing)
    $context.Close()
    $bitmap = New-Object Windows.Media.Imaging.RenderTargetBitmap $size, $size, 96, 96, ([Windows.Media.PixelFormats]::Pbgra32)
    $bitmap.Render($visual)
    $encoder = New-Object Windows.Media.Imaging.PngBitmapEncoder
    $encoder.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($bitmap))
    $stream = New-Object IO.MemoryStream
    $encoder.Save($stream)
    if ($Pictures) { [IO.File]::WriteAllBytes((Join-Path $Pictures "icon_$size.png"), $stream.ToArray()) }
    , $stream.ToArray()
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
$full = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Ico)
[IO.File]::WriteAllBytes($full, $file.ToArray())
"$($sizes.Count) sizes, $($file.Length) bytes"
