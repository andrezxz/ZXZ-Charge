# Build the native multiresolution icon, including small notification-area sizes.
Add-Type -AssemblyName System.Drawing
$sizes = 16, 20, 24, 32, 40, 48, 64, 128, 256
$images = foreach ($s in $sizes) {
    $scale = 4
    $dim = $s * $scale
    $source = [Drawing.Bitmap]::new($dim,$dim)
    $g = [Drawing.Graphics]::FromImage($source)
    $g.SmoothingMode = 'AntiAlias'
    $g.ScaleTransform($dim / 64.0, $dim / 64.0)
    $path = [Drawing.Drawing2D.GraphicsPath]::new()
    $path.AddArc(2,2,30,30,180,90)
    $path.AddArc(32,2,30,30,270,90)
    $path.AddArc(32,32,30,30,0,90)
    $path.AddArc(2,32,30,30,90,90)
    $path.CloseFigure()
    $fill = [Drawing.Drawing2D.LinearGradientBrush]::new([Drawing.Point]::new(8,2),[Drawing.Point]::new(52,62),[Drawing.Color]::FromArgb(181,151,255),[Drawing.Color]::FromArgb(97,57,231))
    $g.FillPath($fill,$path)
    $bolt = [Drawing.Point[]]@(
        [Drawing.Point]::new(32,10), [Drawing.Point]::new(47,10),
        [Drawing.Point]::new(35,28), [Drawing.Point]::new(49,28),
        [Drawing.Point]::new(22,55), [Drawing.Point]::new(28,36),
        [Drawing.Point]::new(15,36))
    $g.FillPolygon([Drawing.Brushes]::White,$bolt)
    $fill.Dispose()
    $path.Dispose()
    $g.Dispose()
    $icon = [Drawing.Bitmap]::new($s,$s)
    $g = [Drawing.Graphics]::FromImage($icon)
    $g.InterpolationMode = 'HighQualityBicubic'
    $g.PixelOffsetMode = 'HighQuality'
    $g.DrawImage($source,0,0,$s,$s)
    $g.Dispose()
    $source.Dispose()
    $ms = [IO.MemoryStream]::new()
    $icon.Save($ms,[Drawing.Imaging.ImageFormat]::Png)
    $icon.Dispose()
    ,$ms.ToArray()
    $ms.Dispose()
}
$out = [IO.MemoryStream]::new()
$writer = [IO.BinaryWriter]::new($out)
$writer.Write([UInt16]0)
$writer.Write([UInt16]1)
$writer.Write([UInt16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i=0; $i -lt $sizes.Count; $i++) {
    $d = [byte]($sizes[$i] % 256)
    $writer.Write($d)
    $writer.Write($d)
    $writer.Write([UInt16]0)
    $writer.Write([UInt16]1)
    $writer.Write([UInt16]32)
    $writer.Write([UInt32]$images[$i].Length)
    $writer.Write([UInt32]$offset)
    $offset += $images[$i].Length
}
foreach ($png in $images) { $writer.Write($png) }
[IO.File]::WriteAllBytes((Join-Path $PSScriptRoot 'app.ico'), $out.ToArray())
$writer.Dispose()
$out.Dispose()
