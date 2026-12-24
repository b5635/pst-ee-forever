# Generates NOPORTLS.BMP, the empty-party-slot portrait the multiplayer lobby shows (54x84, 24-bit). Our own art: a dim silhouette on a dark panel,
# so no portrait placeholder has to come from another game. Output: build\NOPORTLS.BMP (or -Out).
param([string]$Out = (Join-Path (Split-Path $PSScriptRoot -Parent) 'build\NOPORTLS.BMP'))
Add-Type -AssemblyName System.Drawing
$w = 54; $h = 84
$bmp = New-Object System.Drawing.Bitmap $w, $h, ([System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.SmoothingMode = 'AntiAlias'
$bg = New-Object System.Drawing.Drawing2D.LinearGradientBrush((New-Object System.Drawing.Rectangle 0, 0, $w, $h)), ([System.Drawing.Color]::FromArgb(34, 28, 26)), ([System.Drawing.Color]::FromArgb(14, 12, 12)), 90
$g.FillRectangle($bg, 0, 0, $w, $h)
$sil = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(58, 46, 40))
$g.FillEllipse($sil, 17, 14, 20, 24)        # head
$g.FillEllipse($sil, 5, 44, 44, 52)         # shoulders (clipped by the bitmap edge)
$g.Dispose()
New-Item -ItemType Directory -Force -Path (Split-Path $Out -Parent) | Out-Null
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Bmp); $bmp.Dispose()
"wrote $Out ($((Get-Item $Out).Length) bytes)"
