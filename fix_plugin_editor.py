# Python script to fix PluginEditor.cpp
with open(r'C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\Source\PluginEditor.cpp', 'r', encoding='utf-8') as f:
    content = f.read()

# Find the OLD timerCallback (lines 150-305)
old_timer_start = content.find('\nvoid SpectrumEditor::timerCallback(){')
if old_timer_start == -1:
    print("ERROR: Could not find timerCallback start")
    exit(1)

# Find the end of OLD timerCallback - look for the pattern after line 305
# The OLD timerCallback ends with "  }\n\n" followed by orphaned code
old_timer_end = content.find('\n\n  const double diagnosticStartMs=', old_timer_start)
if old_timer_end == -1:
    print("ERROR: Could not find end of OLD timerCallback")
    exit(1)

# The orphaned code ends before "addBubble(){"
orphaned_end = content.find('\naddBubble(){', old_timer_end)
if orphaned_end == -1:
    print("ERROR: Could not find end of orphaned code")
    exit(1)

# The real addBubble function should be "void SpectrumEditor::addBubble(){"
# Fix the missing prefix
real_addbubble_start = content.find('\nvoid SpectrumEditor::mouseDown', orphaned_end)
if real_addbubble_start == -1:
    print("ERROR: Could not find next function")
    exit(1)

print(f"OLD timerCallback: {old_timer_start} to {old_timer_end}")
print(f"Orphaned code: {old_timer_end} to {orphaned_end}")
print(f"Real functions resume at: {real_addbubble_start}")

# The new timerCallback implementation
new_timer = '''
void SpectrumEditor::timerCallback(){
  const double diagnosticStartMs=juce::Time::getMillisecondCounterHiRes();
  signalMeter.updateValues();
  std::array<float,SpectrumProcessor::hop> samples{},samplesRight{},samplesRef{},samplesRefRight{};int processed=0;
  bool sameMode=true;while(processed++<4 && processor.popFFT(samples,&samplesRight,&samplesRef,&samplesRefRight,&sameMode)){
    if(!sameMode)continue;
    std::move(history.begin()+SpectrumProcessor::hop,history.end(),history.begin());std::copy(samples.begin(),samples.end(),history.end()-SpectrumProcessor::hop);std::move(historyRight.begin()+SpectrumProcessor::hop,historyRight.end(),historyRight.begin());std::copy(samplesRight.begin(),samplesRight.end(),historyRight.end()-SpectrumProcessor::hop);std::move(historyRef.begin()+SpectrumProcessor::hop,historyRef.end(),historyRef.begin());std::copy(samplesRef.begin(),samplesRef.end(),historyRef.end()-SpectrumProcessor::hop);std::move(historyRefRight.begin()+SpectrumProcessor::hop,historyRefRight.end(),historyRefRight.begin());std::copy(samplesRefRight.begin(),samplesRefRight.end(),historyRefRight.end()-SpectrumProcessor::hop);historySamples=std::min(SpectrumProcessor::size,historySamples+SpectrumProcessor::hop);if(historySamples<SpectrumProcessor::size || frozen)continue;
    std::array<float,SpectrumProcessor::size*2> d{};std::copy(history.begin(),history.end(),d.begin());window.multiplyWithWindowingTable(d.data(),SpectrumProcessor::size);fft.performFrequencyOnlyForwardTransform(d.data());std::array<float,SpectrumProcessor::size*2> dr{};if(channel.getSelectedId()==4){std::copy(historyRight.begin(),historyRight.end(),dr.begin());window.multiplyWithWindowingTable(dr.data(),SpectrumProcessor::size);fft.performFrequencyOnlyForwardTransform(dr.data());}
    std::array<float,SpectrumProcessor::size*2> refD{},refR{};if(overlayEnabled && processor.referenceCount()>0){std::copy(historyRef.begin(),historyRef.end(),refD.begin());window.multiplyWithWindowingTable(refD.data(),SpectrumProcessor::size);fft.performFrequencyOnlyForwardTransform(refD.data());if(channel.getSelectedId()==4){std::copy(historyRefRight.begin(),historyRefRight.end(),refR.begin());window.multiplyWithWindowingTable(refR.data(),SpectrumProcessor::size);fft.performFrequencyOnlyForwardTransform(refR.data());}}
    const bool hasReference=overlayEnabled && processor.referenceCount()>0;
    int count,first;float divisions;getBandLayout(count,first,divisions);int sig=detail.getSelectedId()*10000+bands.getSelectedId()*1000+zoom.getSelectedId()*100+count;if(sig!=bandSignature){resetBandState();bandSignature=sig;}

    // ---- Metering v6 EXACT per-bin processing (matching Proyecto Deepseek FftAnalyzer) ----
    double sr=processor.currentSampleRate();
    const float fftSize = (float)SpectrumProcessor::size;  // 4096
    const float hop = (float)SpectrumProcessor::hop;       // 1024
    const float hopSec = hop / sr;
    const float winGain = 0.5f;  // Hann window coherent gain
    const float norm = 2.0f / (fftSize * winGain);  // 1.0f / 1024.0f

    // Time mode: 1=Slow(60ms), 2=Medium(20ms), 3=Fast(5ms)
    static const float attackMsForMode[3] = { 60.0f, 20.0f, 5.0f };
    int modeIdx = juce::jlimit(0, 2, mode.getSelectedId()-1);
    float attackMs = attackMsForMode[modeIdx];
    // Release from rate control (matching Metering v6)
    static const float releaseMsForRate[10] = { 5000, 1000, 500, 250, 4, 8, 16, 55, 50, 45 };
    int rateIdx = juce::jlimit(0, 9, rate.getSelectedId()-1);
    float releaseMs = releaseMsForRate[rateIdx];
    float averagingMs = 0.0f;  // No symmetric averaging by default

    // One-pole coefficients (90% in stated time)
    float atkCoef  = (float)std::exp(std::log(0.1) * hopSec / (attackMs * 0.001f));
    float relCoef = (float)std::exp(std::log(0.1) * hopSec / (releaseMs * 0.001f));
    float avgCoef = 0.0f;
    if (averagingMs > 0.5f)
        avgCoef = (float)std::exp(std::log(0.1) * hopSec / (averagingMs * 0.001f));

    // Tilt slope (dB/oct, referenced to 1 kHz)
    float tiltDbPerOct = tiltSlope();

    // Hold time
    int h = hold.getSelectedId(); // 1=off, 2=250ms, 3=500ms, 4=1s, 5=3s, 6=10s, 7=inf
    double holdSec = h==2?0.25 : h==3?0.5 : h==4?1.0 : h==5?3.0 : h==6?10.0 : 1e9;
    double now = juce::Time::getMillisecondCounterHiRes() * 0.001;

    const int nBins = SpectrumProcessor::bins;  // 2048
    const float binWidth = (float)sr / fftSize;

    // ============================================================
    // STEP 1: Per-bin processing (EXACT match to FftAnalyzer::runFrame)
    // Process ALL 2048 bins with attack/release/peak hold per bin
    // ============================================================
    for (int k = 0; k < nBins; ++k) {
        // --- Main signal per-bin ---
        float mag = d[(size_t)k] * norm;
        float db = 20.0f * std::log10(mag + 1e-9f);
        
        // Tilt at bin center frequency
        float freq = k * binWidth;
        if (freq > 0.0f && tiltDbPerOct != 0.0f)
            db += tiltDbPerOct * std::log2(freq / 1000.0f);

        // Optional symmetric averaging
        if (avgCoef > 0.0f)
            binAveraged[(size_t)k] = avgCoef * binAveraged[(size_t)k] + (1.0f - avgCoef) * db;
        else
            binAveraged[(size_t)k] = db;

        // Attack/Release on dB values
        float target = binAveraged[(size_t)k];
        float atkRelCoef = target > binSmoothed[(size_t)k] ? atkCoef : relCoef;
        binSmoothed[(size_t)k] = atkRelCoef * binSmoothed[(size_t)k] + (1.0f - atkRelCoef) * target;

        // Peak hold: 0.5 dB/frame decay when not exceeded
        if (binSmoothed[(size_t)k] > binPeak[(size_t)k])
            binPeak[(size_t)k] = binSmoothed[(size_t)k];
        else
            binPeak[(size_t)k] -= 0.5f;

        binPower[(size_t)k] = std::max(binSmoothed[(size_t)k], binPeak[(size_t)k]);

        // Timed hold per bin
        if (h != 1 && (binPower[(size_t)k] >= binHeld[(size_t)k] || now > binHeldUntil[(size_t)k])) {
            binHeld[(size_t)k] = binPower[(size_t)k];
            binHeldUntil[(size_t)k] = now + holdSec;
        }

        // --- Reference signal per-bin (same ballistics) ---
        if (hasReference) {
            float rmag = refD[(size_t)k] * norm;
            float rdb = 20.0f * std::log10(rmag + 1e-9f);
            if (freq > 0.0f && tiltDbPerOct != 0.0f)
                rdb += tiltDbPerOct * std::log2(freq / 1000.0f);

            if (avgCoef > 0.0f)
                refBinAveraged[(size_t)k] = avgCoef * refBinAveraged[(size_t)k] + (1.0f - avgCoef) * rdb;
            else
                refBinAveraged[(size_t)k] = rdb;

            float rtarget = refBinAveraged[(size_t)k];
            float rAtkRelCoef = rtarget > refBinSmoothed[(size_t)k] ? atkCoef : relCoef;
            refBinSmoothed[(size_t)k] = rAtkRelCoef * refBinSmoothed[(size_t)k] + (1.0f - rAtkRelCoef) * rtarget;

            if (refBinSmoothed[(size_t)k] > refBinPeak[(size_t)k])
                refBinPeak[(size_t)k] = refBinSmoothed[(size_t)k];
            else
                refBinPeak[(size_t)k] -= 0.5f;

            refBinPower[(size_t)k] = std::max(refBinSmoothed[(size_t)k], refBinPeak[(size_t)k]);

            if (h != 1 && (refBinPower[(size_t)k] >= refBinHeld[(size_t)k] || now > refBinHeldUntil[(size_t)k])) {
                refBinHeld[(size_t)k] = refBinPower[(size_t)k];
                refBinHeldUntil[(size_t)k] = now + holdSec;
            }
        }
    }

    // ============================================================
    // STEP 2: Band integration (power sum of processed bin values)
    // ============================================================
    for(int i=0;i<count;++i){
        float low,high;getBandEdges(i,count,first,divisions,low,high);
        if(low>=sr*0.5){
            bandPeak[(size_t)i]=-200; bandPower[(size_t)i]=-200; bandSmoothed[(size_t)i]=-200; bandAveraged[(size_t)i]=-200; bandHeld[(size_t)i]=-200;
            if(hasReference){ referenceBandPeak[(size_t)i]=-200; referenceBandPower[(size_t)i]=-200; referenceBandSmoothed[(size_t)i]=-200; }
            continue;
        }

        int startBin = (int)std::ceil(low / binWidth);
        int endBin = (int)std::floor(high / binWidth);
        startBin = juce::jlimit(0, nBins - 1, startBin);
        endBin = juce::jlimit(0, nBins - 1, endBin);

        // Integrate main signal: power sum of per-bin processed values
        double bandPowerSum = 0.0;
        for (int k = startBin; k <= endBin; ++k)
            bandPowerSum += std::pow(10.0, binPower[(size_t)k] / 10.0);
        
        float db = (bandPowerSum > 0.0) ? (float)(10.0 * std::log10(bandPowerSum + 1e-12)) : -200.0f;
        bandPower[(size_t)i] = db;

        // Peak for this band (max of per-bin peaks)
        float bandPeakDb = -200.0f;
        for (int k = startBin; k <= endBin; ++k)
            if (binPeak[(size_t)k] > bandPeakDb) bandPeakDb = binPeak[(size_t)k];
        bandPeak[(size_t)i] = bandPeakDb;

        // Smoothed for this band (power sum of per-bin smoothed)
        double bandSmoothedSum = 0.0;
        for (int k = startBin; k <= endBin; ++k)
            bandSmoothedSum += std::pow(10.0, binSmoothed[(size_t)k] / 10.0);
        bandSmoothed[(size_t)i] = (bandSmoothedSum > 0.0) ? (float)(10.0 * std::log10(bandSmoothedSum + 1e-12)) : -200.0f;

        // Timed hold for band
        if (h != 1 && (db >= bandHeld[(size_t)i] || now > bandHeldUntil[(size_t)i])) {
            bandHeld[(size_t)i] = db;
            bandHeldUntil[(size_t)i] = now + holdSec;
        }

        // ---- Reference signal band integration ----
        if(hasReference){
            double rBandPowerSum = 0.0;
            for (int k = startBin; k <= endBin; ++k)
                rBandPowerSum += std::pow(10.0, refBinPower[(size_t)k] / 10.0);
            
            float rdb = (rBandPowerSum > 0.0) ? (float)(10.0 * std::log10(rBandPowerSum + 1e-12)) : -200.0f;
            referenceBandPower[(size_t)i] = rdb;

            // Reference peak (max of per-bin peaks)
            float rBandPeakDb = -200.0f;
            for (int k = startBin; k <= endBin; ++k)
                if (refBinPeak[(size_t)k] > rBandPeakDb) rBandPeakDb = refBinPeak[(size_t)k];
            referenceBandPeak[(size_t)i] = rBandPeakDb;

            // Reference smoothed (power sum of per-bin smoothed)
            double rBandSmoothedSum = 0.0;
            for (int k = startBin; k <= endBin; ++k)
                rBandSmoothedSum += std::pow(10.0, refBinSmoothed[(size_t)k] / 10.0);
            referenceBandSmoothed[(size_t)i] = (rBandSmoothedSum > 0.0) ? (float)(10.0 * std::log10(rBandSmoothedSum + 1e-12)) : -200.0f;
        }
    }
   }
  diagnosticLastCallbackMs=juce::Time::getMillisecondCounterHiRes()-diagnosticStartMs;
  diagnosticMaxCallbackMs=std::max(diagnosticMaxCallbackMs,diagnosticLastCallbackMs);
  repaint();
}
'''

# Build new content:
# 1. Everything before OLD timerCallback
# 2. New timerCallback
# 3. Everything after orphaned code (starting from the fixed addBubble)

# Find the actual addBubble function (should be at orphaned_end but needs prefix fix)
# The pattern at orphaned_end is "\naddBubble(){" - we need to make it "\nvoid SpectrumEditor::addBubble(){"

# New content = content[:old_timer_start+1] + new_timer + "\n" + content[orphaned_end+1:]
# But we need to fix the addBubble prefix

# Everything up to and including the newline before OLD timerCallback
prefix = content[:old_timer_start+1]

# The suffix starts at orphaned_end, but we need to fix the addBubble prefix
suffix_start = orphaned_end + 1  # skip the leading newline
suffix = content[suffix_start:]

# Fix the addBubble prefix in suffix
if suffix.startswith('addBubble(){'):
    suffix = 'void SpectrumEditor::addBubble(){' + suffix[len('addBubble(){'):]
    print("Fixed addBubble prefix")

new_content = prefix + new_timer + '\n' + suffix

# Write the fixed file
with open(r'C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\Source\PluginEditor.cpp', 'w', encoding='utf-8') as f:
    f.write(new_content)

print("PluginEditor.cpp fixed successfully!")