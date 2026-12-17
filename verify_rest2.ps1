$cur = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
Write-Host "Total: $($cur.Count)"
for ($i=0; $i -lt $cur.Count; $i++) {
  if ($cur[$i] -like '*Estado de medicion*') { Write-Host ("menu at idx $i: $($cur[$i].Substring(0,120))") }
  if ($cur[$i] -like '*diag9Count*') { Write-Host ("diag9Count at idx $i: $($cur[$i].Substring(0,120))") }
}
for ($i=0; $i -lt $cur.Count; $i++) {
  if ($cur[$i] -like '*kUiVersion*') { Write-Host ("kUiVersion at idx $i: $($cur[$i])") }
}
$all = Get-ChildItem 'C:\Users\locop\Downloads\SpectrumCompare\Source' -Include *.h,*.cpp -Recurse
foreach ($f in $all) {
  $m = Select-String -Path $f.FullName -Pattern 'struct SpectrumAnalyzerTestAccess|class SpectrumAnalyzerTestAccess'
  if ($m) { Write-Host "TestAccess def in $($f.Name):$($m.LineNumber)" }
}
$proc = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginProcessor.h'
for ($i=0; $i -lt $proc.Count; $i++) {
  if ($proc[$i] -like '*order*') { Write-Host "order at $i: $($proc[$i].Substring(0,120))" }
  if ($proc[$i] -like '*size*') { Write-Host "size at $i: $($proc[$i].Substring(0,120))" }
}