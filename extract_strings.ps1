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

# Keywords to search for
$keywords = @("analyzer", "FFT", "fft", "size", "overlap", "window", "tilt", "mode", "bar", "bin", 
              "anchor", "rta", "hold", "time", "release", "averaging", "channel", "numBars", 
              "freqLow", "freqHigh", "magLow", "magHigh", "sampleRate", "SR", "Hz", "band", 
              "peak", "power", "pink", "white", "noise", "No tilt", "+3", "+4.5", "+6", "+9", "dB/oct",
              "No window", "Hann", "Hamming", "Blackman", "Flat", "JTK", "16384", "8192", "32768",
              "2048", "4096", "32768", "Tilt", "default", "Option", "Options", "RealTime", "RTA",
              "Spectrum", "Metering", "63 Hz", "125 Hz", "250 Hz", "1000 Hz", "4000 Hz", "10000 Hz")