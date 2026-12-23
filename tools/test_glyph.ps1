Add-Type -AssemblyName System.Drawing

$root = Split-Path -Parent $PSScriptRoot
$charsFile = Join-Path $PSScriptRoot 'font_chars.txt'
$chars = (Get-Content -Encoding UTF8 -Raw $charsFile)
$uniq = $chars.ToCharArray() | Where-Object { [int]$_ -ge 0x4E00 -and [int]$_ -le 0x9FFF } |
        Sort-Object { [int]$_ } -Unique
Write-Host ("unique CJK chars: " + $uniq.Count)

$font = New-Object System.Drawing.Font('SimSun', 16, [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Pixel)
$fmt = New-Object System.Drawing.StringFormat
$fmt.FormatFlags = [System.Drawing.StringFormatFlags]::NoWrap -bor [System.Drawing.StringFormatFlags]::NoClip

# render a sample of glyphs (first 8 sorted by codepoint)
for ($i = 0; $i -lt [Math]::Min(8, $uniq.Count); $i++) {
    $ch = $uniq[$i]
    $bmp = New-Object System.Drawing.Bitmap 16, 16
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::Black)
    $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::SingleBitPerPixelGridFit
    $g.DrawString([string]$ch, $font, [System.Drawing.Brushes]::White, 0, 0, $fmt)
    $g.Dispose()
    Write-Host ("--- U+{0:X4} ---" -f [int]$ch)
    for ($y = 0; $y -lt 16; $y++) {
        $line = ''
        for ($x = 0; $x -lt 16; $x++) {
            $p = $bmp.GetPixel($x, $y)
            if ($p.R -gt 128) { $line += '#' } else { $line += '.' }
        }
        Write-Host $line
    }
    $bmp.Dispose()
}
