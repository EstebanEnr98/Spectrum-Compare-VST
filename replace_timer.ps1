$path = 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
$c = Get-Content -LiteralPath $path

# Find timerCallback start and end (next void function)
$start = -1; $end = -1
for ($i = 0; $i -lt $c.Count; $i++) {
  if ($start -lt 0 -and $c[$i] -like 'void SpectrumEditor::timerCallback()*') { $start = $i }
  elseif ($start -ge 0 -and $i -gt $start -and $c[$i] -like 'void SpectrumEditor::*()*') { $end = $i; break }
}
if ($start -lt 0 -or $end -lt 0) { throw "Could not find timerCallback boundaries" }
Write-Host "timerCallback: lines $($start+1) to $($end)"

$newTimer = @(
'void SpectrumEditor::timerCallback(){',
' const double diagnosticStartMs=juce::Time::getMillisecondCounterHiRes();',
' signalMeter.updateValues();',
' std::array<float,SpectrumProcessor::hop> samples{},samplesRight{},samplesRef{},samplesRefRight{};int processed=0;',
' bool sameMode=true;while(processed++<4 && processor.popFFT(samples,&samplesRight,&samplesRef,&samplesRefRight,&sameMode)){',
'  if(!sameMode)continue;',
'  std::move(history.begin()+SpectrumProcessor::hop,history.end(),history.begin());std::copy(samples.begin(),samples.end(),history.end()-SpectrumProcessor::hop);std::move(historyRight.begin()+SpectrumProcessor::hop,historyRight.end(),historyRight.begin());std::copy(samplesRight.begin(),samplesRight.end(),historyRight.end()-SpectrumProcessor::hop);std::move(historyRef.begin()+SpectrumProcessor::hop,historyRef.end(),historyRef.begin());std::copy(samplesRef.begin(),samplesRef.end(),historyRef.end()-SpectrumProcessor::hop);std::move(historyRefRight.begin()+SpectrumProcessor::hop,historyRefRight.end(),historyRefRight.begin());std::copy(samplesRefRight.begin(),samplesRefRight.end(),historyRefRight.end()-SpectrumProcessor::hop);historySamples=std::min(SpectrumProcessor::size,historySamples+SpectrumProcessor::hop);if(historySamples<SpectrumProcessor::size || frozen)continue;',
'  std::array<float,SpectrumProcessor::size*2> d{};std::copy(history.begin(),history.end(),d.begin());window.multiplyWithWindowingTable(d.data(),SpectrumProcessor::size);fft.performFrequencyOnlyForwardTransform(d.data());std::array<float,SpectrumProcessor::size*2> dr{};if(channel.getSelectedId()==4){std::copy(historyRight.begin(),historyRight.end(),dr.begin());window.multiplyWithWindowingTable(dr.data(),SpectrumProcessor::size);fft.performFrequencyOnlyForwardTransform(dr.data());}',
'  std::array<float,SpectrumProcessor::size*2> refD{},refR{};if(overlayEnabled && processor.referenceCount()>0){std::copy(historyRef.begin(),historyRef.end(),refD.begin());window.multiplyWithWindowingTable(refD.data(),SpectrumProcessor::size);fft.performFrequencyOnlyForwardTransform(refD.data());if(channel.getSelectedId()==4){std::copy(historyRefRight.begin(),historyRefRight.end(),refR.begin());window.multiplyWithWindowingTable(refR.data(),SpectrumProcessor::size);fft.performFrequencyOnlyForwardTransform(refR.data());}}',
'  const bool hasReference=overlayEnabled && processor.referenceCount()>0;',
'  int count,first;float divisions;getBandLayout(count,first,divisions);int sig=detail.getSelectedId()*10000+bands.getSelectedId()*1000+zoom.getSelectedId()*100+count;if(sig!=bandSignature){resetBandState();bandSignature=sig;}',
'  double sr=processor.currentSampleRate(),now=juce::Time::getMillisecondCounterHiRes()*0.001;float dt=float(SpectrumProcessor::hop/sr);float tau=mode.getSelectedId()==1?0.8f:0.18f;float alpha=1.f-std::exp(-dt/tau);int h=hold.getSelectedId();double seconds=h==2?1:h==3?2:h==4?3:h==5?10:1e9;',
'  for(int i=0;i<count;++i){',
'   float low,high;getBandEdges(i,count,first,divisions,low,high);',
'   if(low>=sr*0.5){bandPeak[(size_t)i]=-120;bandPower[(size_t)i]=0;bandHeld[(size_t)i]=-120;continue;}',
'   double peakSum=0.0;',
'   const bool experimentalPeak=detail.getSelectedId()==3;',
'   double sum=detail.getSelectedId()==7?spectrum_math::bandPeakPowerSoft(d.data(),SpectrumProcessor::size,sr,std::sqrt(low*high)):spectrum_math::bandPeakPower(d.data(),SpectrumProcessor::size,sr,low,high,experimentalPeak?&peakSum:nullptr);',
'   if(!experimentalPeak)peakSum=sum;',
'   if(channel.getSelectedId()==4){',
'    double rightPeak=0.0;',
'    double right=detail.getSelectedId()==7?spectrum_math::bandPeakPowerSoft(dr.data(),SpectrumProcessor::size,sr,std::sqrt(low*high)):spectrum_math::bandPeakPower(dr.data(),SpectrumProcessor::size,sr,low,high,experimentalPeak?&rightPeak:nullptr);',
'    if(!experimentalPeak)rightPeak=right;',
'    sum=(sum+right)*0.5;',
'    peakSum=(peakSum+rightPeak)*0.5;',
'   }',
'   if(hasReference){',
'    double rpeakSum=0.0;',
'    double rsum=detail.getSelectedId()==7?spectrum_math::bandPeakPowerSoft(refD.data(),SpectrumProcessor::size,sr,std::sqrt(low*high)):spectrum_math::bandPeakPower(refD.data(),SpectrumProcessor::size,sr,low,high,experimentalPeak?&rpeakSum:nullptr);',
'    if(!experimentalPeak)rpeakSum=rsum;',
'    if(channel.getSelectedId()==4){',
'     double rpPeak=0.0;',
'     double rp=detail.getSelectedId()==7?spectrum_math::bandPeakPowerSoft(refR.data(),SpectrumProcessor::size,sr,std::sqrt(low*high)):spectrum_math::bandPeakPower(refR.data(),SpectrumProcessor::size,sr,low,high,experimentalPeak?&rpPeak:nullptr);',
'     if(!experimentalPeak)rpPeak=rp;',
'     rsum=(rsum+rp)*0.5;',
'     rpeakSum=(rpeakSum+rpPeak)*0.5;',
'    }',
'    referenceBandPower[size_t(i)]+=(float(rsum)-referenceBandPower[size_t(i)])*alpha;',
'    float rdb=juce::Decibels::gainToDecibels(float(std::sqrt(rpeakSum)),-120.f);',
'    referenceBandPeak[size_t(i)]=std::max(rdb,referenceBandPeak[size_t(i)]-releaseDb()*dt);',
'   }',
'   float value=float(sum);bandPower[(size_t)i]+=(value-bandPower[(size_t)i])*alpha;float db=juce::Decibels::gainToDecibels(float(std::sqrt(peakSum)),-120.f);bandPeak[(size_t)i]=std::max(db,bandPeak[(size_t)i]-releaseDb()*dt);if(h!=1&&(db>=bandHeld[(size_t)i]||now>bandHeldUntil[(size_t)i])){bandHeld[(size_t)i]=db;bandHeldUntil[(size_t)i]=now+seconds;}',
'  }',
' }',
' diagnosticLastCallbackMs=juce::Time::getMillisecondCounterHiRes()-diagnosticStartMs;',
' diagnosticMaxCallbackMs=std::max(diagnosticMaxCallbackMs,diagnosticLastCallbackMs);',
' repaint();',
'}'
)

$new = @($c[0..($start-1)]) + $newTimer + @($c[$end..($c.Count-1)])
[System.IO.File]::WriteAllLines($path, $new)
Write-Host "Done. New total: $($new.Count)"