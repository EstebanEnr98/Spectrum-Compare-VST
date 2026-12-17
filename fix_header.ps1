$path = 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.h'
$c = Get-Content -LiteralPath $path

# Find lines to remove (93-104) and keep line 105 but move diagnostic vars there
$new = @()
for ($i = 0; $i -lt $c.Count; $i++) {
  $line = $c[$i]
  $idx = $i + 1
  # Skip lines 93-104 (the fast window + diag9 comments/members)
  if ($idx -ge 93 -and $idx -le 104) { continue }
  # Line 105: replace with version that has diagnostic vars at end
  if ($idx -eq 105) {
    $new += '  SpectrumProcessor& processor; SignalMeter signalMeter{processor}; juce::dsp::FFT fft{SpectrumProcessor::order}; juce::dsp::WindowingFunction<float> window{SpectrumProcessor::size,juce::dsp::WindowingFunction<float>::hann}; std::array<float,SpectrumProcessor::bins> power{}, peakTrace{}, held{}; std::array<float,512> bandPower{}, bandPeak{}, bandHeld{}, referenceBandPower{}, referenceBandPeak{}; std::array<double,512> bandHeldUntil{}; int bandSignature=-1; std::array<float,SpectrumProcessor::size> history{}, historyRight{}, historyRef{}, historyRefRight{}; int historySamples=0; std::array<double,SpectrumProcessor::bins> heldUntil{}; double diagnosticLastCallbackMs=0.0, diagnosticMaxCallbackMs=0.0;'
    continue
  }
  $new += $line
}
[System.IO.File]::WriteAllLines($path, $new)
Write-Host "Done. Lines: $($new.Count)"