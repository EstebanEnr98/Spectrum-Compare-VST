$cur = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
$out = "Total: $($cur.Count)`r`n"
for ($i=0; $i -lt $cur.Count; $i++) {
  if ($cur[$i] -like '*Estado de medicion*') { $out += "menu at idx $i: $($cur[$i].Substring(0,[Math]::Min(120,$cur[$i].Length)))`r`n" }
  if ($cur[$i] -like '*diag9Count*') { $out += "diag9Count at idx $i: $($cur[$i].Substring(0,[Math]::Min(120,$cur[$i].Length)))`r`n" }
  if ($cur[$i] -like '*kUiVersion*') { $out += "kUiVersion at idx $i: $($cur[$i])`r`n" }
}
$all = Get-ChildItem 'C:\Users\locop\Downloads\SpectrumCompare\Source' -Include *.h,*.cpp -Recurse
foreach ($f in $all) {
  $m = Select-String -Path $f.FullName -Pattern 'struct SpectrumAnalyzerTestAccess|class SpectrumAnalyzerTestAccess'
  if ($m) { $out += "TestAccess def in $($f.Name):$($m.LineNumber)`r`n" }
}
$proc = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginProcessor.h'
for ($i=0; $i -lt $proc.Count; $i++) {
  if ($proc[$i] -like '*order*') { $out += "order at $i: $($proc[$i].Substring(0,[Math]::Min(120,$proc[$i].Length)))`r`n" }
  if ($proc[$i] -like '*size*') { $out += "size at $i: $($proc[$i].Substring(0,[Math]::Min(120,$proc[$i].Length)))`r`n" }
}
Set-Content 'C:\Users\locop\Downloads\SpectrumCompare\verify_out.txt' $out
Write-Host "done, see verify_out.txt"