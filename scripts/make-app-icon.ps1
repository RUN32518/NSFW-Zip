# Typeset the four letters from scratch with the local Windows Georgia font.
# ICO frames use PNG encoding supported by Windows 10.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$root = Split-Path $PSScriptRoot
$family = [Drawing.FontFamily]::new('Georgia')
$ink = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(16,20,24))
$sizes = @(16,20,24,32,40,48,64,96,128,256)
$frames = @()
foreach ($size in $sizes) {
    $bmp = [Drawing.Bitmap]::new($size,$size)
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [Drawing.Drawing2D.PixelOffsetMode]::Half
    $tile = [Drawing.Drawing2D.GraphicsPath]::new()
    $d = [single]($size * 0.19)
    $tile.AddArc(0.0,0.0,$d,$d,180.0,90.0)
    $tile.AddArc(($size-$d),0.0,$d,$d,270.0,90.0)
    $tile.AddArc(($size-$d),($size-$d),$d,$d,0.0,90.0)
    $tile.AddArc(0.0,($size-$d),$d,$d,90.0,90.0)
    $tile.CloseFigure()
    $g.FillPath([Drawing.Brushes]::White,$tile)
    $tile.Dispose()
    # On the taskbar or title bar, give each letter half of the available width.
    $small = $size -le 32
    $rows = if ($small) { 'NS','FW' } else { 'NSFW' }
    $style = if ($size -le 24) { 1 } else { 0 }
    $row = 0
    foreach ($word in $rows) {
        $path = [Drawing.Drawing2D.GraphicsPath]::new()
        $path.AddString($word,$family,$style,256,[Drawing.Point]::Empty,[Drawing.StringFormat]::GenericTypographic)
        $box = $path.GetBounds()
        $width = $size * 0.91
        $height = if ($small) { $size * 0.382 } else { $width * $box.Height / $box.Width }
        $center = if ($small) { $size * (0.28 + $row * 0.44) } else { $size / 2 }
        $sx = $width / $box.Width
        $sy = $height / $box.Height
        $tx = ($size - $width)/2 - $box.Left*$sx
        $ty = $center - $height/2 - $box.Top*$sy
        $matrix = [Drawing.Drawing2D.Matrix]::new($sx,0,0,$sy,$tx,$ty)
        $path.Transform($matrix)
        $g.FillPath($ink,$path)
        $matrix.Dispose()
        $path.Dispose()
        $row++
    }
    $g.Dispose()
    $stream = [IO.MemoryStream]::new()
    $bmp.Save($stream,[Drawing.Imaging.ImageFormat]::Png)
    $frames += ,$stream.ToArray()
    $stream.Dispose()
    $bmp.Dispose()
}
$family.Dispose()
$ink.Dispose()
$icon = Join-Path $root 'CPP\7zip\UI\FileManager\NSFW-Zip.ico'
$writer = [IO.BinaryWriter]::new([IO.File]::Create($icon))
try {
    $writer.Write([uint16]0)
    $writer.Write([uint16]1)
    $writer.Write([uint16]$sizes.Count)
    $offset = 6 + $sizes.Count*16
    for ($i=0; $i -lt $sizes.Count; $i++) {
        $dim = [byte]($sizes[$i] % 256)
        $writer.Write($dim)
        $writer.Write($dim)
        $writer.Write([uint16]0)
        $writer.Write([uint16]1)
        $writer.Write([uint16]32)
        $writer.Write([int]$frames[$i].Length)
        $writer.Write([int]$offset)
        $offset += $frames[$i].Length
    }
    foreach ($frame in $frames) { $writer.Write([byte[]]$frame) }
} finally { $writer.Dispose() }
