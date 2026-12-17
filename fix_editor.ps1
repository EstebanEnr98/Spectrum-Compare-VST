$path = 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
$c = Get-Content -LiteralPath $path
Write-Host "Total lines: $($c.Count)"
Write-Host "L5: $($c[4])"
Write-Host "L6: $($c[5])"
Write-Host "L177: $($c[176])"
Write-Host "L178: [$($c[177])]"
Write-Host "L179: $($c[178])"