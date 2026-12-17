$lines = [System.IO.File]::ReadAllLines('C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.h')
$l = $lines[46]
Write-Host ('LEN: ' + $l.Length)
Write-Host ('FIRST 100: ' + $l.Substring(0, [Math]::Min(100, $l.Length)))
Write-Host ('LAST 100: ' + $l.Substring([Math]::Max(0, $l.Length - 100)))
