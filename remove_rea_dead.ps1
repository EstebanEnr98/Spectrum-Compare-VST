$path = 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
$lines = [System.IO.File]::ReadAllLines($path)
# Remove lines 1-154 (indices 0-153), keep 155+ (index 154+)
# The constructor starts at original line 155
$new = $lines[154..($lines.Count-1)]
[System.IO.File]::WriteAllLines($path, $new)
Write-Host "Removed REA experimental code. New line count: $($new.Count)"