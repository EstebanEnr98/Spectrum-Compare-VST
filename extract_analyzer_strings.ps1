# Extract ASCII strings from binary and filter for analyzer parameters
$binaryPath = "C:\Users\locop\Downloads\SpectrumCompare\Metering v6.vst3\Contents\x86_64-win\Metering v6.vst3"
$bytes = [System.IO.File]::ReadAllBytes($binaryPath)

# Extract strings of 8+ printable characters
$strings = @()
$current = ""
foreach ($b in $bytes) {
    if ($b -ge 32 -and $b -le 126) {
        $current += [char]$b
    } else {
        if ($current.Length -ge 8) {
            $strings += $current
        }
        $current = ""
    }
}
if ($current.Length -ge 8) { $strings += $current }

# Keywords to search for (case-insensitive matching via -clike)
$keywords = @("analyzer", "FFT", "fft", "Tilt", "default", "Hz", "dB/oct", 
              "No tilt", "+3", "+4.5", "+6", "+9", "Hann", "Hamming", "Blackman", 
              "Flat", "JTK", "Channel", "Time", "Release", "Averaging", "NumBars",
              "Bandwidth", "Window", "Overlap", "Mode", "Hold", "SampleRate", "SR",
              "Band", "Peak", "Power", "Noise", "White", "Pink", "Anchor", "Bin",
              "Size", "Ratio", "Options")

$filtered = $strings | Where-Object {
    $match = $false
    foreach ($kw in $keywords) {
        if ($_ -clike "*$kw*") {
            $match = $true
            break
        }
    }
    $match
}

Write-Host "=== Relevant Strings from Metering v6.vst3 ==="
$filtered | Sort-Object -Unique | Select-Object -First 300 | ForEach-Object { Write-Host $_ }