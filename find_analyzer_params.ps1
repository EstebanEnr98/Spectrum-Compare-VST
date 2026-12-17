# Find analyzer parameter defaults in binary
$path = "C:\Users\locop\Downloads\SpectrumCompare\Metering v6.vst3\Contents\x86_64-win\Metering v6.vst3"
$bytes = [System.IO.File]::ReadAllBytes($path)

# Extract strings
$strings = @()
$current = ""
foreach ($b in $bytes) {
    if ($b -ge 32 -and $b -le 126) {
        $current += [char]$b
    } else {
        if ($current.Length -ge 4) {
            $strings.Add($current)
        }
        $current = ""
    }
}
if ($current.Length -ge 4) { $strings.Add($current) }

# Keywords for parameter names
$keywords = @("analyzerFFTSize", "analyzerFFTOverlapRatio", "analyzerFFTWindow", 
              "analyzerChannelMode", "analyzerTimeMode", "analyzerHold", 
              "analyzerAveraging", "analyzerRelease", "analyzerNumBars", 
              "analyzerTilt", "analyzerFreqLow", "analyzerFreqHigh", 
              "analyzerMagLow", "analyzerMagHigh", "analyzerDisplayMode", 
              "analyzerEnabled", "analyzerVisible", "rtaPeakHoldTime", 
              "rtaTilt", "FFT", "Hz", "dB/oct", "No tilt", 
              "Option", "Band", "Channel", "Time", "Release", "Averaging")

$filtered = $strings | Where-Object {
    $match = $false
    foreach ($kw in $keywords) {
        if ($_ -like "*$kw*") {
            $match = $true
            break
        }
    }
    $match
}

Write-Host "=== Analyzer Parameters Found ==="
$filtered | Sort-Object -Unique | Select-Object -First 200