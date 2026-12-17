$cur = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
Write-Host "Total: $($cur.Count)"
# Find settings menu text
for ($i=0; $i -lt $cur.Count; $i++) {
  if ($cur[$i] -like '*Estado de medicion*') { Write-Host ("menu at idx $i: {0}" -f $cur[$i].Substring(0,120)) }
  if ($cur[$i] -like '*diag9Count*') { Write-Host ("diag9Count at idx $i: {0}" -f $cur[$i].Substring(0,120)) }
}
# Find paint() kUiVersion
for ($i=0; $i -lt $cur.Count; $i++) {
  if ($cur[$i] -like '*kUiVersion*') { Write-Host ("kUiVersion at idx $i: {0}" -f $cur[$i]) }
}
# Check if SpectrumAnalyzerTestAccess is defined anywhere
$all = Get-ChildItem 'C:\Users\locop\Downloads\SpectrumCompare\Source' -Include *.h,*.cpp -Recurse
foreach ($f in $all) {
  $m = Select-String -Path $f.FullName -Pattern 'struct SpectrumAnalyzerTestAccess|class SpectrumAnalyzerTestAccess'
  if ($m) { Write-Host ("TestAccess def in {0}:{1}" -f $f.Name, $m.LineNumber) }
}
# Check PluginProcessor.h order
$proc = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginProcessor.h'
for ($i=0; $i -lt $proc.Count; $i++) {
  if ($proc[$i] -like '*order*') { Write-Host ("order at {0}: {1}" -f $i, $proc[$i].Substring(0,120)) }
  if ($proc[$i] -like '*size*') { Write-Host ("size at {0}: {1}" -f $i, $proc[$i].Substring(0,120)) }
}