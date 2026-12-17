$cur = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
$out = "Total: $($cur.Count)`r`n"
for ($i=0; $i -lt $cur.Count; $i++) {
  $line = $cur[$i]
  if ($line -like '*Estado de medicion*') { $out += "menu at idx $i: $($line.Substring(0,[Math]::Min(120,$line.Length)))`r`n" }
  if ($line -like '*diag9Count*') { $out += "diag9Count at idx $i: $($line.Substring(0,[Math]::Min(120,$line.Length)))`r`n" }
  if ($line -like '*kUiVersion*') { $out += "kUiVersion at idx $i: $line`r`n" }
}
$all = Get-ChildItem 'C:\Users\locop\Downloads\SpectrumCompare\Source' -Include *.h,*.cpp -Recurse
foreach ($f in $all) {
  $m = Select-String -Path $f.FullName -Pattern 'struct SpectrumAnalyzerTestAccess|class SpectrumAnalyzerTestAccess'
  if ($m) { $out += "TestAccess def in $($f.Name):$($m.LineNumber)`r`n" }
}
$proc = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginProcessor.h'
for ($i=0; $i -lt $proc.Count; $i++) {
  $pline = $proc[$i]
  if ($pline -like '*order*') { $out += "order at $i: $($pline.Substring(0,[Math]::Min(120,$pline.Length)))`r`n" }
  if ($pline -like '*size*') { $out += "size at $i: $($pline.Substring(0,[Math]::Min(120,$pline.Length)))`r`n" }
}
Set-Content 'C:\Users\locop\Downloads\SpectrumCompare\verify_out.txt' $out
Write-Host "done"