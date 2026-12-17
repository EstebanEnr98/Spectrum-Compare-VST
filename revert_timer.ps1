$path = 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
$c = Get-Content -LiteralPath $path
Write-Host "Total lines: $($c.Count)"
# Find timerCallback start
$start = -1
for ($i = 0; $i -lt $c.Count; $i++) { if ($c[$i] -like 'void SpectrumEditor::timerCallback()*') { $start = $i; break } }
Write-Host "timerCallback starts at line $($start+1): $($c[$start])"
# Find end: line 'void SpectrumEditor::addBubble()*'
$end = -1
for ($i = $start; $i -lt $c.Count; $i++) { if ($c[$i] -like 'void SpectrumEditor::addBubble()*') { $end = $i; break } }
Write-Host "addBubble at line $($end+1)"
Write-Host "Last line before addBubble: [$($c[$end-1])]"
Write-Host "First line after timerCallback start: $($c[$start+1])"
