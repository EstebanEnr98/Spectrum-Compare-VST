$bkPath = 'C:\Users\locop\Downloads\SpectrumCompare\Respaldos_VST3\PluginEditor_antes_prueba11_2026-11-26_01-29-26_b0c78e3c8ed44f98ae9238508870f292.cpp'
$curPath = 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
$bk = Get-Content -LiteralPath $bkPath
$cur = Get-Content -LiteralPath $curPath

# Sanity checks
if ($bk[5] -notlike '*Prueba 11 experimental*') { throw 'bk[5] unexpected' }
if ($bk[126] -notlike '*} // namespace spectrum11*') { throw 'bk[126] unexpected' }
if ($bk[131] -notlike '*spectrum9ConcentratedNoiseGain*') { throw 'bk[131] unexpected' }
if ($bk[154] -notlike 'SpectrumEditor::SpectrumEditor*') { throw 'bk[154] unexpected' }
if ($bk[291] -notlike 'void SpectrumEditor::timerCallback()*') { throw 'bk[291] unexpected' }
if ($bk[377] -notlike 'void SpectrumEditor::addBubble()*') { throw 'bk[377] unexpected' }

$curTimerIdx = -1; $curAddIdx = -1
for ($i=0; $i -lt $cur.Count; $i++) {
  if ($curTimerIdx -lt 0 -and $cur[$i] -like 'void SpectrumEditor::timerCallback()*') { $curTimerIdx = $i }
  if ($cur[$i] -like 'void SpectrumEditor::addBubble()*') { $curAddIdx = $i; break }
}
if ($curTimerIdx -lt 0 -or $curAddIdx -lt 0) { throw 'current markers not found' }
Write-Host "cur timer=$curTimerIdx add=$curAddIdx"

# Splice: includes (0..4) + experimental block (bk 5..152) + rest of current (5..timerIdx-1) + backup timerCallback (bk 291..376) + rest of current (addIdx..end)
$new = @()
$new += $cur[0..4]                       # 5 include lines
$new += $bk[5..152]                      # experimental block
$new += $cur[5..($curTimerIdx-1)]        # constructor etc up to before timerCallback
$new += $bk[291..376]                    # backup timerCallback
$new += $cur[$curAddIdx..($cur.Count-1)] # addBubble onward
[System.IO.File]::WriteAllLines($curPath, $new)
Write-Host "New total lines: $($new.Count)"
