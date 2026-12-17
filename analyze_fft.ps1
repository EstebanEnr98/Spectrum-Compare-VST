$bytes = [System.IO.File]::ReadAllBytes("C:\Users\locop\Downloads\SpectrumCompare\Metering v6.vst3\Contents\x86_64-win\Metering v6.vst3")

# FFT sizes as little-endian float bytes
$fftSizes = @(
    @{Size=2048; Bytes=[byte[]](0x00, 0x00, 0x00, 0x45)},
    @{Size=4096; Bytes=[byte[]](0x00, 0x00, 0x80, 0x45)},
    @{Size=8192; Bytes=[byte[]](0x00, 0x00, 0x00, 0x46)},
    @{Size=16384; Bytes=[byte[]](0x00, 0x00, 0x80, 0x46)},
    @{Size=32768; Bytes=[byte[]](0x00, 0x00, 0x00, 0x47)}
)

foreach ($item in $fftSizes) {
    $size = $item.Size
    $needle = $item.Bytes
    $positions = @()
    for ($i = 0; $i -lt ($bytes.Length - 4); $i++) {
        if ($bytes[$i] -eq $needle[0] -and $bytes[$i+1] -eq $needle[1] -and
            $bytes[$i+2] -eq $needle[2] -and $bytes[$i+3] -eq $needle[3]) {
            $positions += $i
        }
    }
    Write-Host "FFT size $size found at $($positions.Count) positions: $($positions -join ', ')"
    
    # Show context for first position
    if ($positions.Count -gt 0) {
        $i = $positions[0]
        $context = ""
        for ($j = [Math]::Max(0, $i - 80); $j -lt [Math]::Min($bytes.Length, $i + 80); $j++) {
            $b = $bytes[$j]
            if ($b -ge 32 -and $b -le 126) {
                $context = $context + [char]$b
            } else {
                $context = $context + '.'
            }
        }
        Write-Host "  Context: $context"
    }
}