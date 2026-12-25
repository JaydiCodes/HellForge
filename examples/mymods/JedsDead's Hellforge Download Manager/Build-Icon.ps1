# Draws the app's icon: HellForge's red corners around a down arrow. Writes the .ico for the EXE and window, and a
# 512-pixel logo.png for the Nexus registration, into src/App/Assets. Run it again after changing the drawing.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$assets = Join-Path $PSScriptRoot 'src/App/Assets'
New-Item -ItemType Directory -Force $assets | Out-Null

# Drawn on a 16 x 16 grid with whole numbers, so that the edges stay sharp at 16, 32, 48 and larger.
$corner = 1,1, 6,1, 6,3, 3,3, 3,6, 1,6
$arrow = 7,4, 9,4, 9,8, 12,8, 8,12, 4,8, 7,8

function Get-IconPng([int]$size) {
    $bitmap = New-Object System.Drawing.Bitmap $size, $size
    $g = [System.Drawing.Graphics]::FromImage($bitmap)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
    $g.Clear([System.Drawing.ColorTranslator]::FromHtml('#101216'))
    $red = New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml('#E5392B'))
    $unit = $size / 16
    $shapes = @(,$arrow)
    foreach ($flipX in $false, $true) {
        foreach ($flipY in $false, $true) {
            $shape = for ($i = 0; $i -lt $corner.Count; $i += 2) {
                if ($flipX) { 16 - $corner[$i] } else { $corner[$i] }
                if ($flipY) { 16 - $corner[$i + 1] } else { $corner[$i + 1] }
            }
            $shapes += ,$shape
        }
    }
    foreach ($shape in $shapes) {
        $points = for ($i = 0; $i -lt $shape.Count; $i += 2) {
            New-Object System.Drawing.PointF ($shape[$i] * $unit), ($shape[$i + 1] * $unit)
        }
        $g.FillPolygon($red, [System.Drawing.PointF[]]$points)
    }
    $red.Dispose()
    $g.Dispose()
    $stream = New-Object System.IO.MemoryStream
    $bitmap.Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
    $bitmap.Dispose()
    return ,$stream.ToArray()
}

$sizes = 16, 24, 32, 48, 64, 128, 256
$pngs = foreach ($size in $sizes) { ,(Get-IconPng $size) }
$out = New-Object System.IO.MemoryStream
$writer = New-Object System.IO.BinaryWriter $out
$writer.Write([uint16]0); $writer.Write([uint16]1); $writer.Write([uint16]$sizes.Count) # ICONDIR
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $dimension = $sizes[$i] % 256 # the format writes 256 as 0
    $writer.Write([byte]$dimension); $writer.Write([byte]$dimension); $writer.Write([uint16]0)
    $writer.Write([uint16]1); $writer.Write([uint16]32); $writer.Write([uint32]$pngs[$i].Length); $writer.Write([uint32]$offset)
    $offset += $pngs[$i].Length
}
foreach ($png in $pngs) { $writer.Write($png) }
$writer.Flush()
[System.IO.File]::WriteAllBytes((Join-Path $assets 'icon.ico'), $out.ToArray())
[System.IO.File]::WriteAllBytes((Join-Path $assets 'logo.png'), (Get-IconPng 512))
Write-Host "Icons written to $assets"
