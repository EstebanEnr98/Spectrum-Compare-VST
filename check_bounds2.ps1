$bk = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Respaldos_VST3\PluginEditor_antes_prueba11_2026-11-26_01-29-26_b0c78e3c8ed44f98ae9238508870f292.cpp'
for ($i=0; $i -lt $bk.Count; $i++) {
  if ($bk[$i] -like 'SpectrumEditor::SpectrumEditor*') { Write-Host "constructor at idx $i"; break }
}
# find closing brace of namespace spectrum9ConcentratedNoiseGain region: print lines 100-180 briefly
for ($i=120; $i -lt 180; $i++) { $t=$bk[$i]; if ($t.Length -gt 100) { $t=$t.Substring(0,100) }; Write-Host ("{0}: {1}" -f $i, $t) }
