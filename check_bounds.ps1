$bk = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Respaldos_VST3\PluginEditor_antes_prueba11_2026-11-26_01-29-26_b0c78e3c8ed44f98ae9238508870f292.cpp'
Write-Host "Backup total: $($bk.Count)"
Write-Host "bk[5]  : $($bk[5])"
Write-Host "bk[176]: $($bk[176])"
Write-Host "bk[177]: [$($bk[177])]"
Write-Host "bk[178]: $($bk[178])"
Write-Host "bk[291]: $($bk[291])"
Write-Host "bk[376]: $($bk[376])"
Write-Host "bk[377]: $($bk[377])"
$cur = Get-Content -LiteralPath 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
Write-Host "Current total: $($cur.Count)"
for ($i=0; $i -lt $cur.Count; $i++) { if ($cur[$i] -like 'void SpectrumEditor::timerCallback()*') { Write-Host "cur timerCallback at idx $i" } }
for ($i=0; $i -lt $cur.Count; $i++) { if ($cur[$i] -like 'void SpectrumEditor::addBubble()*') { Write-Host "cur addBubble at idx $i" } }
