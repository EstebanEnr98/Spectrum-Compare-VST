$path = 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
$c = Get-Content -LiteralPath $path
# Keep lines 0-4 (first 5 lines: includes) + lines 177-436 (from blank line after experimental code to end)
$new = @($c[0..4]) + @($c[177..($c.Count-1)])
[System.IO.File]::WriteAllLines($path, $new)
Write-Host "Done. New line count: $($new.Count)"