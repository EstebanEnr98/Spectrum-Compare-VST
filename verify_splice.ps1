$cur = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
Write-Host "Total: $($cur.Count)"
Write-Host "--- seam 1 (includes -> experimental block) ---"
for ($i=0; $i -lt 10; $i++) { $t=$cur[$i]; if ($t.Length -gt 90) { $t=$t.Substring(0,90) }; Write-Host ("{0}: {1}" -f $i, $t) }
Write-Host "--- seam 2 (end experimental -> constructor) ---"
for ($i=150; $i -lt 165; $i++) { $t=$cur[$i]; if ($t.Length -gt 90) { $t=$t.Substring(0,90) }; Write-Host ("{0}: {1}" -f $i, $t) }
Write-Host "--- markers ---"
for ($i=0; $i -lt $cur.Count; $i++) {
  if ($cur[$i] -like 'void SpectrumEditor::timerCallback()*') { Write-Host "timerCallback idx $i" }
  if ($cur[$i] -like 'void SpectrumEditor::addBubble()*') { Write-Host "addBubble idx $i" }
}
Write-Host "--- leftover check ---"
$bad = Select-String -Path 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp' -Pattern 'applyMeteringWindow','applyTiltGain','spectrum12','fftData','calibration'
if ($bad) { foreach ($b in $bad) { Write-Host ("LEFTOVER {0}: {1}" -f $b.LineNumber, $b.Line.Substring(0,[Math]::Min(100,$b.Line.Length))) } } else { Write-Host 'clean' }
# Compare restored timerCallback with backup
$bk = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Respaldos_VST3\PluginEditor_antes_prueba11_2026-11-26_01-29-26_b0c78e3c8ed44f98ae9238508870f292.cpp'
$curTimer=-1; for ($i=0; $i -lt $cur.Count; $i++) { if ($cur[$i] -like 'void SpectrumEditor::timerCallback()*') { $curTimer=$i; break } }
$same = $true
for ($j=0; $j -le 85; $j++) {
  $a = $bk[291+$j]; $b = $cur[$curTimer+$j]
  if ($a -ne $b) { $same=$false; Write-Host ("DIFF at +{0}:`n  bk : {1}`n  cur: {2}" -f $j, $a.Substring(0,[Math]::Min(120,$a.Length)), $b.Substring(0,[Math]::Min(120,$b.Length))) }
}
if ($same) { Write-Host 'timerCallback identical to backup (first 86 lines)' }
