function Check-Braces($path) {
    $lines = [System.IO.File]::ReadAllLines($path)
    $bal = 0
    Write-Host "=== $path ($($lines.Count) lines) ==="
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $o = ([regex]::Matches($lines[$i], '\{')).Count
        $c = ([regex]::Matches($lines[$i], '\}')).Count
        $bal += $o - $c
        if ($o -ne $c -or $bal -lt 0) {
            Write-Host ("L{0}: open={1} close={2} balance={3}" -f ($i+1), $o, $c, $bal)
        }
    }
    Write-Host "FINAL balance: $bal"
}
Check-Braces 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.h'
Check-Braces 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
Check-Braces 'C:\Users\locop\Downloads\SpectrumCompare\Source\SpectrumMath.h'
Check-Braces 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginProcessor.h'
