# Regenerates src/app.ico (same ring design the tray draws at runtime).
# Usage: powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
Add-Type -AssemblyName System.Drawing

$out   = Join-Path $PSScriptRoot '..\src\app.ico'
$sizes = 16, 20, 24, 32, 40, 48, 64, 256
$blue  = [System.Drawing.Color]::FromArgb(255, 0x2F, 0x80, 0xED)
$white = [System.Drawing.Brushes]::White

$frames = foreach ($s in $sizes) {
    $bmp = New-Object System.Drawing.Bitmap($s, $s, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.Clear([System.Drawing.Color]::Transparent)
    $brush = New-Object System.Drawing.SolidBrush($blue)
    $c = $s / 2.0; $r = $c - 0.5; $r1 = $r * 0.56; $r2 = $r * 0.30
    $g.FillEllipse($brush, [single]($c - $r),  [single]($c - $r),  [single](2 * $r),  [single](2 * $r))
    $g.FillEllipse($white, [single]($c - $r1), [single]($c - $r1), [single](2 * $r1), [single](2 * $r1))
    $g.FillEllipse($brush, [single]($c - $r2), [single]($c - $r2), [single](2 * $r2), [single](2 * $r2))
    $g.Dispose()
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    , $ms.ToArray()
}

$fs = [System.IO.File]::Create($out)
$w = New-Object System.IO.BinaryWriter($fs)
$w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]; $d = $frames[$i]
    $dim = if ($s -ge 256) { 0 } else { $s }
    $w.Write([byte]$dim); $w.Write([byte]$dim); $w.Write([byte]0); $w.Write([byte]0)
    $w.Write([uint16]1); $w.Write([uint16]32)
    $w.Write([uint32]$d.Length); $w.Write([uint32]$offset)
    $offset += $d.Length
}
foreach ($d in $frames) { $w.Write($d) }
$w.Close()
Write-Host "wrote $out"
