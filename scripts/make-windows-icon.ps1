# Makes the sizes of the icon that native/windows/resources.c puts in bloodcast.exe from assets/icon.png.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$root = Split-Path $PSScriptRoot
New-Item -ItemType Directory -Force "$root/assets/windows" | Out-Null
$from = [System.Drawing.Image]::FromFile("$root/assets/icon.png")
foreach ($side in 16, 20, 24, 32, 40, 48, 64, 256) {
    $small = New-Object System.Drawing.Bitmap $side, $side, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($small)
    $g.InterpolationMode = 'HighQualityBicubic'
    $g.PixelOffsetMode = 'HighQuality'
    $how = New-Object System.Drawing.Imaging.ImageAttributes
    $how.SetWrapMode('TileFlipXY')
    $g.DrawImage($from, (New-Object System.Drawing.Rectangle 0, 0, $side, $side), 0, 0, $from.Width, $from.Height, 'Pixel', $how)
    $g.Dispose()
    $small.Save("$root/assets/windows/icon-$side.png", [System.Drawing.Imaging.ImageFormat]::Png)
    $small.Dispose()
}
$from.Dispose()
