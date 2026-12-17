import re

# Read the original PluginEditor.h from the conversation
original = """#include "MeterBallistics.h"
#pragma once
#include "PluginProcessor.h"
#include "CustomPresets.h"

class SubtleCombo : public juce::ComboBox {
public:
 SubtleCombo(){setAlpha(0.58f);}
 void mouseEnter(const juce::MouseEvent& e) override {setAlpha(1.f);juce::ComboBox::mouseEnter(e);}
 void mouseExit(const juce::MouseEvent& e) override {setAlpha(0.58f);juce::ComboBox::mouseExit(e);}
};

class GraphViewButton : public juce::TextButton {
public:
 GraphViewButton() { setTooltip("Alternar vista de grafico"); setTitle("Alternar vista de grafico"); }
 void paintButton(juce::Graphics& g, bool hover, bool down) override {
   if (hover || down) { g.setColour(juce::Colour(0xff40566a)); g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(2),4.f); }
   g.setColour(juce::Colour(0xffc7d6e1));
   const float cx=getWidth()*0.5f, cy=getHeight()*0.5f, r=7.f, l=4.f;
   for (int sx : {-1,1}) for (int sy : {-1,1}) {
    float x=cx+sx*r, y=cy+sy*r;
    g.drawLine(x,y,x-sx*l,y,1.6f);g.drawLine(x,y,x,y-sy*l,1.6f);
   }
  }
};

class SettingsIconButton : public juce::TextButton {
public:
 SettingsIconButton(){setTooltip("Ajustes");setTitle("Ajustes");}
 void paintButton(juce::Graphics& g,bool hover,bool down) override {
  if(hover||down){g.setColour(juce::Colour(0xff40566a));g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(2),4.f);}
  const float x=getWidth()*0.5f,y=getHeight()*0.5f;juce::Path gear;gear.addEllipse(x-6.f,y-6.f,12.f,12.f);
  for(int i=0;i<8;++i){juce::Path tooth;tooth.addRoundedRectangle(x-2.f,y-9.f,4.f,5.f,0.8f);tooth.applyTransform(juce::AffineTransform::rotation(float(i)*juce::MathConstants<float>::pi/4.f,x,y));gear.addPath(tooth);}
  g.setColour(juce::Colour(0xffc7d6e1));g.fillPath(gear);g.setColour(juce::Colour(0xff263746));g.fillEllipse(x-2.7f,y-2.7f,5.4f,5.4f);
 }
};

class GraphActionButton : public juce::TextButton {
public:
 enum Kind { snowflake, overlay }; explicit GraphActionButton(Kind k):kind(k){}
 std::function<void()> onRightClick;
 void mouseDown(const juce::MouseEvent& e) override {if(e.mods.isRightButtonDown()){if(onRightClick)onRightClick();}else juce::TextButton::mouseDown(e);}
 void mouseUp(const juce::MouseEvent& e) override {if(!e.mods.isRightButtonDown())juce::TextButton::mouseUp(e);}
 void paintButton(juce::Graphics& g,bool hover,bool down) override {
  if(getToggleState() || hover || down){g.setColour(getToggleState()?juce::Colour(0xff435f77):juce::Colour(0xff40566a));g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(2),5.f);}
  g.setColour(juce::Colour(0xffc7d6e1));float x=getWidth()*0.5f,y=getHeight()*0.5f;
  if(kind==snowflake){for(int i=0;i<3;++i){float a=float(i)*juce::MathConstants<float>::pi/3.f,dx=8.f*std::cos(a),dy=8.f*std::sin(a);g.drawLine(x-dx,y-dy,x+dx,y+dy,1.5f);for(int sign:{-1,1}){float ex=x+sign*dx,ey=y+sign*dy,px=-dy/8.f,py=dx/8.f;g.drawLine(ex,ey,ex-sign*dx*0.35f+px*2.5f,ey-sign*dy*0.35f+py*2.5f,1.2f);g.drawLine(ex,ey,ex-sign*dx*0.35f-px*2.5f,ey-sign*dy*0.35f-py*2.5f,1.2f);}}
  else {juce::Path p;p.addRoundedRectangle(-8.f,-4.f,12.f,8.f,4.f);p.addRoundedRectangle(-4.f,-4.f,12.f,8.f,4.f);p.applyTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::pi/4.f).translated(x,y));g.strokePath(p,juce::PathStrokeType(1.6f));}
 }
private:
 Kind kind;
};

class ABButton : public juce::TextButton {
public:
 ABButton():juce::TextButton("A: mezcla"){setTitle("Alternar A/B");setTooltip("A: mezcla / B: referencia");}
 void paintButton(juce::Graphics& g,bool hover,bool down) override {auto r=getLocalBounds().toFloat().reduced(2);g.setColour(juce::Colour(0xff172737));g.fillRoundedRectangle(r,8);g.setColour(juce::Colour(0xff496785));g.drawRoundedRectangle(r,8,1);auto half=r.reduced(3);half.setWidth(half.getWidth()*0.5f);if(getToggleState())half.translate(half.getWidth(),0);g.setColour(juce::Colour(hover||down?0xff507eae:0xff385e87));g.fillRoundedRectangle(half,5);g.setColour(juce::Colour(0xffd1deed));g.setFont(13.f);g.drawText("A",0,0,getWidth()/2,getHeight(),juce::Justification::centred);g.drawText("B",getWidth()/2,0,getWidth()/2,getHeight(),juce::Justification::centred);}
};

class SignalMeter : public juce::Component, public juce::SettableTooltipClient {
public:
 explicit SignalMeter(SpectrumProcessor& p):processor(p){setTitle("Medidor de entrada");setTooltip("Numero superior: pico retenido 1 s y con descenso. Clic arriba: Peak / True Peak; clic en el centro: reiniciar maximos; clic abajo: LUFS S / RMS / LUFS M. Entrada.");showTruePeak=bool(processor.getUiSetting("meterTruePeak",false));showRms=bool(processor.getUiSetting("meterShowRms",false));showShortTerm=bool(processor.getUiSetting("meterLufsShort",true));processor.pendingSamplePeak.exchange(0.f);processor.pendingTruePeak.exchange(0.f);}
 bool showTruePeak=false,showRms=false,showShortTerm=true; float peakDb=-120,livePeakDb=-120,levelDb=-120; bool frozen=false;
 void updateValues(){
  const auto now=juce::Time::getMillisecondCounterHiRes();
  const double dt=lastUpdateMs>0?(now-lastUpdateMs)/1000.0:0.0; lastUpdateMs=now;
  const float sample=processor.pendingSamplePeak.exchange(0.f,std::memory_order_relaxed);
  const float tp=processor.pendingTruePeak.exchange(0.f,std::memory_order_relaxed);
  if(frozen)return;
  const bool unsupported=showTruePeak && processor.currentSampleRate()>=192000;
  const float level=juce::Decibels::gainToDecibels(showTruePeak?tp:sample,-200.f);
  meterDisplay.advance(unsupported?-200.f:level,dt);
  peakDb=unsupported?-120.f:meterDisplay.held;livePeakDb=unsupported?-120.f:meterDisplay.bar;
  levelDb=showRms?juce::Decibels::gainToDecibels(processor.meterRms.load(),-120.f):(showShortTerm?processor.meterLufsShort.load():processor.meterLufs.load());repaint();
 }
 void mouseDown(const juce::MouseEvent& e) override {if(e.position.y<42){showTruePeak=!showTruePeak;resetDisplay();processor.setUiSetting("meterTruePeak",showTruePeak);}else if(e.position.y>getHeight()-42){if(!showRms){showRms=true;}else if(showShortTerm){showRms=false;showShortTerm=false;}else{showRms=false;showShortTerm=true;}processor.setUiSetting("meterShowRms",showRms);processor.setUiSetting("meterLufsShort",showShortTerm);}else {resetDisplay();}updateValues();repaint();}
 void paint(juce::Graphics& g) override {auto b=getLocalBounds().toFloat();g.setColour(juce::Colour(0xff202f3d));g.fillRoundedRectangle(b,8);g.setColour(juce::Colour(0xffaabac7));g.setFont(7.f);g.drawText("v0.3.4",0,0,getWidth(),8,juce::Justification::centred);g.setFont(10.f);g.drawText(showTruePeak?"TRUE PEAK":"PEAK",0,8,getWidth(),14,juce::Justification::centred);g.setFont(15.f);g.setColour(juce::Colours::white);g.drawText(peakDb<=-119.f?"--":juce::String(peakDb,1),0,23,getWidth(),20,juce::Justification::centred);g.setFont(10.f);g.setColour(juce::Colour(0xffaabac7));g.drawText(showRms?"RMS":(showShortTerm?"LUFS S":"LUFS M"),0,getHeight()-19,getWidth(),16,juce::Justification::centred);g.setFont(15.f);g.setColour(juce::Colours::white);g.drawText(levelDb<=-119.f?"--":juce::String(levelDb,1),0,getHeight()-39,getWidth(),20,juce::Justification::centred);float top=49.f,bottom=float(getHeight()-44),h=bottom-top;int steps=int(h/6);float norm=juce::jlimit(0.f,1.f,(livePeakDb+48.f)/48.f);for(int i=0;i<steps;++i){float y=bottom-(i+1)*6.f;g.setColour((i+1)<=norm*steps?juce::Colour(0xff467fc3):juce::Colour(0xff344758));g.fillRoundedRectangle(11,y,float(getWidth()-22),3.5f,1.5f);}float py=bottom-h*juce::jlimit(0.f,1.f,(peakDb+48.f)/48.f);g.setColour(juce::Colour(0xff91bbfb));g.fillRoundedRectangle(10,py,float(getWidth()-20),3,1.5f);}
private:
 void resetDisplay(){meterDisplay.reset();processor.pendingSamplePeak.exchange(0.f,std::memory_order_relaxed);processor.pendingTruePeak.exchange(0.f,std::memory_order_relaxed);processor.resetMeterPeaks.store(true);}
 SpectrumProcessor& processor; MeterBallistics meterDisplay; double lastUpdateMs=0;
};

class SpectrumEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
 // Version visible en la esquina del grafico. Subir en cada tanda de cambios
 // (OC 0.4 -> OC 0.5 -> OC 0.6...) para saber que build esta cargada.
 static constexpr const char* kUiVersion = "OC 0.4";
 explicit SpectrumEditor(SpectrumProcessor&); ~SpectrumEditor() override=default;
 void paint(juce::Graphics&) override; void resized() override; void mouseDown(const juce::MouseEvent&) override; void mouseDrag(const juce::MouseEvent&) override; void mouseUp(const juce::MouseEvent&) override; void mouseDoubleClick(const juce::MouseEvent&) override; bool keyPressed(const juce::KeyPress&) override;
private:
 friend struct SpectrumAnalyzerTestAccess;
 void timerCallback() override; void applyAnalyzerProfile(int profileId); void addBubble(); void saveBubbles(); void loadBubbles(); float xForHz(float) const; float yForDb(float) const;
 SpectrumProcessor& processor; SignalMeter signalMeter{processor}; juce::dsp::FFT fft{SpectrumProcessor::order}; juce::dsp::WindowingFunction<float> window{SpectrumProcessor::size,juce::dsp::WindowingFunction<float>::hann}; std::array<float,SpectrumProcessor::bins> power{}, peakTrace{}, held{}; std::array<float,512> bandPower{}, bandPeak{}, bandHeld{}, referenceBandPower{}, referenceBandPeak{}, referenceBandSmoothed{}; std::array<float,512> bandSmoothed{}, bandAveraged{}; std::array<double,512> bandHeldUntil{}; float coefAttack=0, coefRelease=0, coefAverage=0; int bandSignature=-1; std::array<float,SpectrumProcessor::size> history{}, historyRight{}, historyRef{}, historyRefRight{}; int historySamples=0; std::array<double,SpectrumProcessor::bins> heldUntil{}; double diagnosticLastCallbackMs=0.0, diagnosticMaxCallbackMs=0.0;
 struct PresetMark { juce::String name; float low, high, db; }; struct SongPreset { juce::String name, type; std::vector<PresetMark> marks; };
 juce::ComboBox analyzerProfile, mode, hold, refs, bands, top, range, rate, songs, tilt, anchor, zoom, detail, channel, axis, graphHeight; SubtleCombo genre, element; juce::TextButton load{"Cargar referencia"}, add{"+ Burbuja"}, clear{"Limpiar"}, reset{"Reset"}, presetPrev{"<"}, presetNext{">"}, presetActions{"..."}, undoButton{juce::String::fromUTF8("\xe2\x86\xb6")}, redoButton{juce::String::fromUTF8("\xe2\x86\xb7")}, stereoButton{"Estereo"}, monoButton{"Mono"}, sideButton{"Side"}; ABButton ab; GraphViewButton graphOnly; SettingsIconButton settings; GraphActionButton freezeButton{GraphActionButton::snowflake}, overlayButton{GraphActionButton::overlay}; bool frozen=false, overlayEnabled=true, infiniteByButton=false; int holdBeforeInfinite=1; juce::Label status; juce::Slider displayGain; std::unique_ptr<juce::FileChooser> chooser; juce::Rectangle<float> graph;
 struct Bubble {juce::String genre,name; float hz,db;}; std::vector<Bubble> bubbles; std::vector<std::vector<Bubble>> undoHistory, redoHistory; bool dragRecorded=false, inspecting=false; juce::Point<float> inspectPoint; void checkpointBubbles(); void undoBubbles(); void redoBubbles(); void updateUndoButtons(); int dragging=-1; double lastFrame=0;
 CustomPresets customPresets{juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("SpectrumCompare").getChildFile("UserPresets.xml")}; bool customLibraryReady=false; void refreshCustomPresets(int selectedId); void showPresetMenu(); void promptPresetName(bool rename); juce::ValueTree captureUserPreset()const; void loadUserPreset(int index); void reportPresetResult(const juce::Result& result); static std::vector<SongPreset> makeSongPresets(); std::vector<SongPreset> songPresets; bool graphView=false, settingsOpen=false; void updateVisibility(); void showSettingsMenu(); void setGraphView(bool); void getBandLayout(int& count, int& first, float& divisions) const; void getBandEdges(int index, int count, int first, float divisions, float& low, float& high) const; void resetBandState(); float tiltSlope() const; float lowHz() const; float highHz() const; float topDb() const; float rangeDb() const; float releaseDb() const; int numBands() const;
 JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpectrumEditor)
};"""

# The original member variables line:
old_vars = """SpectrumProcessor& processor; SignalMeter signalMeter{processor}; juce::dsp::FFT fft{SpectrumProcessor::order}; juce::dsp::WindowingFunction<float> window{SpectrumProcessor::size,juce::dsp::WindowingFunction<float>::hann}; std::array<float,SpectrumProcessor::bins> power{}, peakTrace{}, held{}; std::array<float,512> bandPower{}, bandPeak{}, bandHeld{}, referenceBandPower{}, referenceBandPeak{}, referenceBandSmoothed{}; std::array<float,512> bandSmoothed{}, bandAveraged{}; std::array<double,512> bandHeldUntil{}; float coefAttack=0, coefRelease=0, coefAverage=0; int bandSignature=-1; std::array<float,SpectrumProcessor::size> history{}, historyRight{}, historyRef{}, historyRefRight{}; int historySamples=0; std::array<double,SpectrumProcessor::bins> heldUntil{}; double diagnosticLastCallbackMs=0.0, diagnosticMaxCallbackMs=0.0;"""

new_vars = """SpectrumProcessor& processor; SignalMeter signalMeter{processor}; juce::dsp::FFT fft{SpectrumProcessor::order}; juce::dsp::WindowingFunction<float> window{SpectrumProcessor::size,juce::dsp::WindowingFunction<float>::hann}; 
 
 // Per-bin state (matching MeteringClone FftAnalyzer: 2048 bins for FFT size 4096)
 std::array<float,SpectrumProcessor::bins> binSmoothed{}, binPeak{}, binAveraged{}, binPower{}, binHeld{};  // Main signal per-bin
 std::array<float,SpectrumProcessor::bins> refBinSmoothed{}, refBinPeak{}, refBinAveraged{}, refBinPower{};    // Reference signal per-bin
 std::array<double,SpectrumProcessor::bins> binHeldUntil{}, refBinHeldUntil{};
 
 // Band-level output (for display - 512 max bands)
 std::array<float,512> bandPower{}, bandPeak{}, bandHeld{}, referenceBandPower{}, referenceBandPeak{}, referenceBandSmoothed{};
 std::array<float,512> bandSmoothed{}, bandAveraged{}; std::array<double,512> bandHeldUntil{};
 
 float coefAttack=0, coefRelease=0, coefAverage=0; int bandSignature=-1; 
 std::array<float,SpectrumProcessor::size> history{}, historyRight{}, historyRef{}, historyRefRight{}; 
 int historySamples=0; std::array<double,SpectrumProcessor::bins> heldUntil{}; 
 double diagnosticLastCallbackMs=0.0, diagnosticMaxCallbackMs=0.0;"""

if old_vars in original:
    modified = original.replace(old_vars, new_vars)
    with open(r'C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\Source\PluginEditor.h', 'w', encoding='utf-8') as f:
        f.write(modified)
    print('PluginEditor.h updated successfully!')
else:
    print('ERROR: Could not find the original member variables pattern')
    idx = original.find('SpectrumProcessor& processor; SignalMeter signalMeter')
    if idx != -1:
        print(f'Found at index {idx}: {original[idx:idx+200]}')
    else:
        print('Pattern not found at all')