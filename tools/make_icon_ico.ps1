# Generate scheda_icon.ico (multi-size) from resources/scheda_icon.png.
#
# Entries are classic uncompressed DIB (BITMAPINFOHEADER + bottom-up
# BGRA rows + all-zero AND mask). PNG-compressed ICO entries are NOT
# readable by CreateIconFromResourceEx (returns NULL, no error), which
# breaks scheda::icon_load_hicon; DIB entries work with LoadImage,
# CreateIconFromResourceEx and rc.exe alike. 32bpp BGRA keeps the
# per-pixel alpha of the source artwork.
#
# Run manually after replacing the source PNG (the CMake build embeds
# whatever .ico/.png is on disk).
param(
    [string]$Png = "E:\source\prjs\scheda\resources\scheda_icon.png",
    [string]$Ico = "E:\source\prjs\scheda\resources\scheda_icon.ico"
)

Add-Type -AssemblyName System.Drawing

$sizes = 256, 128, 64, 48, 32, 24, 16

$src = New-Object System.Drawing.Bitmap($Png)

# Render one size as a DIB payload byte array. The trailing comma keeps
# the byte array intact: PowerShell would otherwise unroll it into a
# stream of single bytes when the function returns.
function Get-DibBytes([int]$s) {
    $bmp = New-Object System.Drawing.Bitmap($s, $s, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.DrawImage($src, 0, 0, $s, $s)
    $g.Dispose()

    $rect = New-Object System.Drawing.Rectangle(0, 0, $s, $s)
    $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $stride = $data.Stride
    $buf = New-Object byte[] ($stride * $s)
    [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $buf, 0, $buf.Length)
    $bmp.UnlockBits($data)
    $bmp.Dispose()

    # DIB entry: BITMAPINFOHEADER + bottom-up BGRA rows + AND mask.
    # biHeight = 2*h: the XOR bitmap followed by the AND mask; the mask
    # is all zero because the alpha lives in the BGRA bytes.
    $maskStride = [int]([math]::Ceiling($s / 32.0)) * 4
    $xorSize = $s * $s * 4
    $ms = New-Object System.IO.MemoryStream
    $bw = New-Object System.IO.BinaryWriter($ms)
    $bw.Write([uint32]40)                    # biSize
    $bw.Write([int32]$s)                     # biWidth
    $bw.Write([int32]($s * 2))               # biHeight (XOR + AND)
    $bw.Write([uint16]1)                     # biPlanes
    $bw.Write([uint16]32)                    # biBitCount
    $bw.Write([uint32]0)                     # biCompression (BI_RGB)
    $bw.Write([uint32]($xorSize + $s * $maskStride)) # biSizeImage
    $bw.Write([int32]0)                      # biXPelsPerMeter
    $bw.Write([int32]0)                      # biYPelsPerMeter
    $bw.Write([uint32]0)                     # biClrUsed
    $bw.Write([uint32]0)                     # biClrImportant
    for ($y = $s - 1; $y -ge 0; $y--) {      # bottom-up
        $bw.Write($buf, $y * $stride, $s * 4)
    }
    $mask = New-Object byte[] $maskStride
    for ($y = 0; $y -lt $s; $y++) {
        $bw.Write($mask, 0, $maskStride)
    }
    $bw.Flush()
    $bytes = [byte[]]$ms.ToArray()
    $bw.Dispose()
    $ms.Dispose()
    return , $bytes
}

# Generic lists keep the payloads as intact byte[] (no PS array unrolling).
$size_list = New-Object 'System.Collections.Generic.List[int]'
$data_list = New-Object 'System.Collections.Generic.List[byte[]]'
foreach ($s in $sizes) {
    $size_list.Add($s)
    $data_list.Add((Get-DibBytes $s))
}
$src.Dispose()

$stream = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter($stream)

# ICONDIR
$bw.Write([uint16]0)                       # reserved
$bw.Write([uint16]1)                       # type: icon
$bw.Write([uint16]$size_list.Count)        # count

# ICONDIRENTRY table
$offset = 6 + 16 * $size_list.Count
for ($i = 0; $i -lt $size_list.Count; $i++) {
    $s = $size_list[$i]; $data = $data_list[$i]
    $bw.Write([byte]$(if ($s -ge 256) { 0 } else { $s }))  # width (0 = 256)
    $bw.Write([byte]$(if ($s -ge 256) { 0 } else { $s }))  # height
    $bw.Write([byte]0)                     # palette colors
    $bw.Write([byte]0)                     # reserved
    $bw.Write([uint16]1)                   # planes
    $bw.Write([uint16]32)                  # bit count
    $bw.Write([uint32]$data.Length)        # bytes in resource
    $bw.Write([uint32]$offset)             # image offset
    $offset += $data.Length
}

# DIB payloads
foreach ($data in $data_list) {
    $bw.Write([byte[]]$data)
}

$bw.Flush()
[System.IO.File]::WriteAllBytes($Ico, $stream.ToArray())
$bw.Dispose()
$stream.Dispose()

$out = Get-Item $Ico
Write-Output ("wrote {0} ({1} bytes, sizes: {2})" -f $out.FullName, $out.Length, ($sizes -join ','))
