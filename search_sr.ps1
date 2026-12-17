$bytes = [System.IO.File]::ReadAllBytes("C:\Users\locop\Downloads\SpectrumCompare\Metering v6.vst3\Contents\x86_64-win\Metering v6.vst3")
$srBytes = [BitConverter]::GetBytes([float]192000.0)
Write-Host "192000 as float bytes: $(($srBytes | ForEach-Object { '{0:X2}' -f $_ }) -join ' ')"

# Find all occurrences
$positions = @()
for ($i = 0; $i -lt ($bytes.Length - 4); $i++) {
    if ($bytes[$i] -eq $srBytes[0] -and $bytes[$i+1] -eq $srBytes[1] -and
        $bytes[$i+2] -eq $srBytes[2] -and $bytes[$i+3] -eq $srBytes[3]) {
        $positions += $i
    }
}

Write-Host "Found 192000 at positions: $($positions -join ', ')"

# Show context for first occurrence
if ($positions.Count -gt 0) {
    $i = $positions[0]
    $context = ""
    for ($j = [Math]::Max(0, $i - 80); $j -lt [Math]::Min($bytes.Length, $i + 80); $j++) {
        $b = $bytes[$j]
        if ($b -ge 32 -and $b -le 126) {
            $context += [char]$b
        } else {
            $context += '.'
        }
    }
    Write-Host "Context around first match: $context"
}