# Python script to write the complete PluginEditor.cpp
content = '''#include "PluginEditor.h"
#include "SongPresets.h"
#include "SpectrumMath.h"
#include <vector>
#include <utility>

// Static per-bin state for Metering v6 exact processing (matching MeteringClone FftAnalyzer)
static const int kNumBins = 2048;  // SpectrumProcessor::bins
static float s_binSmoothed[kNumBins];
static float s_binPeak[kNumBins];
static float s_binAveraged[kNumBins];
static float s_binPower[kNumBins];
static float s_binHeld[kNumBins];
static double s_binHeldUntil[kNumBins];

static float s_refBinSmoothed[kNumBins];
static float s_refBinPeak[kNumBins];
static float s_refBinAveraged[kNumBins];
static float s_refBinPower[kNumBins];
static float s_refBinHeld[kNumBins];
static double s_refBinHeldUntil[kNumBins];

static bool s_binStateInitialized = false;

void initBinState() {
    if (s_binStateInitialized) return;
    for (int i = 0; i < kNumBins; ++i) {
        s_binSmoothed[i] = -200.0f;
        s_binPeak[i] = -200.0f;
        s_binAveraged[i] = -200.0f;
        s_binPower[i] = -200.0f;
        s_binHeld[i] = -200.0f;
        s_binHeldUntil[i] = 0.0;
        s_refBinSmoothed[i] = -200.0f;
        s_refBinPeak[i] = -200.0f;
        s_refBinAveraged[i] = -200.0f;
        s_refBinPower[i] = -200.0f;
        s_refBinHeld[i] = -200.0f;
        s_refBinHeldUntil[i] = 0.0;
    }
    s_binStateInitialized = true;
}

#include "PluginEditor.h"
#include "SongPresets.h"
#include "SpectrumMath.h"
#include <vector>
#include <utility>

SpectrumEditor::SpectrumEditor(SpectrumProcessor& p):AudioProcessorEditor(&p),processor(p){
 addAndMakeVisible(signalMeter);setSize(1040,780);setResizable(true,true);setResizeLimits(800,650,1800,1200);setOpaque(true);
 for(auto* c:{&analyzerProfile,&mode,&hold,&refs,static_cast<juce::ComboBox*>(&genre),static_cast<juce::ComboBox*>(&element),&bands,&top,&range,&rate,&songs,&tilt,&anchor,&zoom,&detail,&channel,&axis,&graphHeight}){addAndMakeVisible(c);c->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff384d62));c->setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff475a6c));c->setColour(juce::ComboBox::textColourId,juce::Colour(0xffd7e7df));}
 for(auto* b:{&load,static_cast<juce::TextButton*>(&ab),&add,&clear,&reset,static_cast<juce::TextButton*>(&graphOnly),static_cast<juce::TextButton*>(&settings),&presetPrev,&presetNext,&presetActions,&undoButton,&redoButton,&stereoButton,&monoButton,&sideButton,static_cast<juce::TextButton*>(&freezeButton),static_cast<juce::TextButton*>(&overlayButton)}){addAndMakeVisible(b);b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff394e63));b->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffd2e0e9));}addAndMakeVisible(status); addAndMakeVisible(displayGain);displayGain.setSliderStyle(juce::Slider::LinearHorizontal);displayGain.setTextBoxStyle(juce::Slider::TextBoxRight,false,70,24);displayGain.setRange(-36.0,36.0,0.5);displayGain.setValue(0.0,juce::dontSendNotification);displayGain.setTextValueSuffix(" dB");displayGain.setColour(juce::Slider::textBoxTextColourId,juce::Colour(0xffd7e7df));displayGain.setColour(juce::Slider::trackColourId,juce::Colour(0xff72add0));displayGain.onValueChange=[this]{repaint();};
 mode.addItemList({"RMS lento","RMS rapido","Peak","Peak + RMS"},1);mode.setSelectedId(3);hold.addItemList({"Apagado","1 s","2 s","3 s","10 s","Infinito"},1);hold.setSelectedId(1);bands.addItemList({"31","63","127"},1);bands.setSelectedId(2);top.addItemList({"+10 dB","+5 dB","0 dB","-5 dB"},1);top.setSelectedId(3);range.addItemList({"40 dB","60 dB","80 dB","100 dB","50 dB","90 dB","130 dB"},1);range.setSelectedId(5);rate.addItemList({"5 dB/s","11.8 dB/s","24 dB/s","48 dB/s","250 ms (240 dB/s)","500 ms (120 dB/s)","1000 ms (60 dB/s)","18 dB/s (experimental)","20 dB/s (experimental)","22 dB/s (experimental)"},1);rate.setSelectedId(2);
 analyzerProfile.addItem("Logic",1);analyzerProfile.addItem("T-Racks",2);analyzerProfile.setTextWhenNothingSelected("Personalizado");analyzerProfile.setTooltip("Selecciona ajustes iniciales del analizador; no cambia la estetica ni el audio");
 genre.addItemList({"General","Pop","Rock","Hip-hop","House","Techno","Drum & Bass"},1);genre.setSelectedId(1);element.addItemList({"Sub","Kick","Bajo","Caja","Voz","Lead","Hi-hat","Otro"},1);element.setSelectedId(1);
 songPresets=makeSongPresets(); songs.addItem("Sin preset",1); for(int i=0;i<int(songPresets.size());++i)songs.addItem(songPresets[(size_t)i].name,i+2); songs.setSelectedId(1); tilt.addItemList({"Tilt 0 dB/oct","Tilt +3 dB/oct","+4.5 dB/oct","+6 dB/oct"},1);tilt.setSelectedId(1);zoom.addItemList({"Completo: 16 Hz - 22 kHz","Graves: 16 - 250 Hz","Graves: 16 - 500 Hz"},1);zoom.setSelectedId(1);detail.addItemList({"Normal","Alta: 255 bandas","1/6 octava","1 octava","1/3 octava","1/12 octava","1/6 suave (experimental)"},1);detail.setSelectedId(3);anchor.addItemList({"Ancla -20 dBFS","Ancla -15 dBFS","Ancla -10 dBFS","Ancla -5 dBFS","Ancla 0 dBFS"},1);anchor.setSelectedId(3);channel.addItemList({"Mono (L+R)/2","L","R","Estereo (potencia L/R)","Side (L-R)/2"},1);channel.setSelectedId(1);axis.addItemList({"Logic","T-RackS"},1);axis.setSelectedId(1);graphHeight.addItemList({"97 %","98 %","99 %","99.5 %","100 %","100.5 %","101 %","102 %","103 %"},1);graphHeight.setSelectedId(3);setWantsKeyboardFocus(true);
 auto libraryResult=customPresets.load();customLibraryReady=libraryResult.wasOk();if(!customLibraryReady)reportPresetResult(libraryResult);refreshCustomPresets(1);presetActions.setTooltip("Crear, guardar o renombrar preset personal");presetActions.onClick=[this]{showPresetMenu();};
 songs.setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff263746));songs.setColour(juce::ComboBox::outlineColourId,juce::Colours::transparentBlack);
 for(auto* b:{&presetPrev,&presetNext}) { b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff263746)); }
 presetPrev.setTooltip("Preset anterior");presetNext.setTooltip("Preset siguiente");
 presetPrev.onClick=[this]{int index=songs.getSelectedItemIndex(); if(index>0)songs.setSelectedItemIndex(index-1,juce::sendNotificationSync);};
 presetNext.onClick=[this]{int index=songs.getSelectedItemIndex(); if(index+1<songs.getNumItems())songs.setSelectedItemIndex(index+1,juce::sendNotificationSync);};
 undoButton.setTitle("Deshacer burbujas");undoButton.setTooltip("Deshacer cambio de burbujas");redoButton.setTitle("Rehacer burbujas");redoButton.setTooltip("Rehacer cambio de burbujas");undoButton.onClick=[this]{undoBubbles();};redoButton.onClick=[this]{redoBubbles();};updateUndoButtons();
 freezeButton.setTitle("Freeze");freezeButton.setTooltip("Click: congelar espectro; clic derecho: retencion infinita");freezeButton.onClick=[this]{frozen=!frozen;signalMeter.frozen=frozen;freezeButton.setToggleState(frozen || infiniteByButton,juce::dontSendNotification);repaint();};freezeButton.onRightClick=[this]{if(!infiniteByButton){holdBeforeInfinite=hold.getSelectedId();hold.setSelectedId(6,juce::sendNotificationSync);infiniteByButton=true;}else{hold.setSelectedId(holdBeforeInfinite,juce::sendNotificationSync);infiniteByButton=false;}freezeButton.setToggleState(frozen || infiniteByButton,juce::dontSendNotification);repaint();};
 overlayButton.setTitle("Overlay");overlayButton.setTooltip("Mostrar u ocultar curva de referencia en tiempo real");overlayEnabled=bool(processor.getUiSetting("overlayEnabled",true));overlayButton.setToggleState(overlayEnabled,juce::dontSendNotification);overlayButton.onClick=[this]{overlayEnabled=!overlayEnabled;overlayButton.setToggleState(overlayEnabled,juce::dontSendNotification);processor.setUiSetting("overlayEnabled",overlayEnabled);repaint();};
 auto* channelSelector = &channel;
 stereoButton.onClick = [channelSelector] { channelSelector->setSelectedId(4, juce::sendNotificationSync); };
 monoButton.onClick = [channelSelector] { channelSelector->setSelectedId(1, juce::sendNotificationSync); };
 sideButton.onClick = [channelSelector] { channelSelector->setSelectedId(5, juce::sendNotificationSync); };
 settings.onClick=[this]{showSettingsMenu();}; channel.onChange=[this]{processor.analysisChannel.store(channel.getSelectedId()-1); history.fill(0);historyRight.fill(0);historyRef.fill(0);historyRefRight.fill(0);historySamples=0;resetBandState();stereoButton.setToggleState(channel.getSelectedId()==4,juce::dontSendNotification);monoButton.setToggleState(channel.getSelectedId()==1,juce::dontSendNotification);sideButton.setToggleState(channel.getSelectedId()==5,juce::dontSendNotification);status.setText("Canal de analisis cambiado; la senal de audio no se modifica",juce::dontSendNotification);}; graphOnly.onClick=[this]{setGraphView(!graphView);}; songs.onChange=[this]{int id=songs.getSelectedId(),i=id-2;if(id>=10000)loadUserPreset(id-10000);else if(i>=0 && i<int(songPresets.size()))status.setText("Preset: "+songPresets[(size_t)i].type+" | niveles transcritos, no calibrados",juce::dontSendNotification);repaint();};tilt.onChange=[this]{repaint();};zoom.onChange=[this]{repaint();};detail.onChange=[this]{repaint();};anchor.onChange=[this]{repaint();};
 status.setColour(juce::Label::textColourId,juce::Colour(0xff9bafbd));status.setText("Peak equiv. senoidal | RMS por banda | referencia en tiempo real",juce::dontSendNotification);
 load.onClick=[this]{chooser=std::make_unique<juce::FileChooser>("Seleccionar referencia",juce::File{},"*.wav;*.aif;*.aiff;*.mp3");juce::Component::SafePointer<SpectrumEditor> safe(this);chooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,[safe](const juce::FileChooser& c){if(!safe)return;auto file=c.getResult();if(!file.existsAsFile())return;juce::String error;if(safe->processor.loadReference(file,error)){safe->refs.addItem(safe->processor.referenceName(safe->processor.referenceCount()-1),safe->processor.referenceCount());safe->refs.setSelectedId(safe->processor.referenceCount(),juce::dontSendNotification);safe->status.setText("Referencia cargada: overlay en vivo | A/B sin ajuste de volumen",juce::dontSendNotification);}else safe->status.setText(error,juce::dontSendNotification);});};
 refs.onChange=[this]{processor.selectReference(refs.getSelectedId()-1);};ab.onClick=[this]{if(processor.referenceCount()==0){status.setText("Carga una referencia antes de activar B.",juce::dontSendNotification);if(graphView)juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,"Referencia","Carga una referencia antes de activar B.");return;}bool state=!processor.audition.load();processor.audition.store(state);ab.setToggleState(state,juce::dontSendNotification);ab.setButtonText(state?"B: referencia":"A: mezcla");};
 add.onClick=[this]{addBubble();};clear.onClick=[this]{if(bubbles.empty())return;checkpointBubbles();bubbles.clear();saveBubbles();repaint();};reset.onClick=[this]{resetBandState();repaint();};hold.onChange=[this]{bandHeld.fill(-120);bandHeldUntil.fill(0);}; genre.onChange=[this]{repaint();};
 for(auto* c:{&mode,&bands,&top,&range,&rate,&tilt,&anchor,&zoom,&detail,&axis})c->onChange=[this]{repaint();};// Restore editor settings stored in the processor, then persist every subsequent change.
 bool hadSavedAnalyzerSettings=false;
 for (const char* key : {"mode","hold","bands","top","range","rate","tilt","zoom","detail","channel","axis","graphHeight","anchor","genre","element","songs"})
  if (int(processor.getUiSetting(juce::Identifier(key),-987654)) != -987654) {hadSavedAnalyzerSettings=true;break;}
 const int savedProfile=int(processor.getUiSetting("analyzerProfile",0));
 const bool newInstance=savedProfile==0 && !hadSavedAnalyzerSettings;
 analyzerProfile.setSelectedId(savedProfile==1 || savedProfile==2 ? savedProfile : (newInstance?2:0),juce::dontSendNotification);
 const std::pair<juce::ComboBox*,const char*> saved[]={{&mode,"mode"},{&hold,"hold"},{&genre,"genre"},{&element,"element"},{&bands,"bands"},{&top,"top"},{&range,"range"},{&rate,"rate"},{&songs,"songs"},{&tilt,"tilt"},{&anchor,"anchor"},{&zoom,"zoom"},{&detail,"detail"},{&channel,"channel"},{&axis,"axis"},{&graphHeight,"graphHeight"}};
 for(auto entry:saved){auto* box=entry.first;juce::Identifier key(entry.second);int id=int(processor.getUiSetting(key,box->getSelectedId()));if(box->indexOfItemId(id)>=0)box->setSelectedId(id,juce::dontSendNotification);auto previous=box->onChange;box->onChange=[this,box,key,previous]{if(previous)previous();processor.setUiSetting(key,box->getSelectedId());repaint();};}
 analyzerProfile.onChange=[this]{const int id=analyzerProfile.getSelectedId();if(id==1 || id==2){processor.setUiSetting("analyzerProfile",id);applyAnalyzerProfile(id);}};
 if(newInstance){processor.setUiSetting("analyzerProfile",2);applyAnalyzerProfile(2);}
 processor.analysisChannel.store(channel.getSelectedId()-1);stereoButton.setToggleState(channel.getSelectedId()==4,juce::dontSendNotification);monoButton.setToggleState(channel.getSelectedId()==1,juce::dontSendNotification);sideButton.setToggleState(channel.getSelectedId()==5,juce::dontSendNotification);
 double savedGain=double(processor.getUiSetting("bubbleGain",0.0));displayGain.setValue(savedGain,juce::dontSendNotification);displayGain.onValueChange=[this]{processor.setUiSetting("bubbleGain",displayGain.getValue());repaint();};
 resetBandState();loadBubbles();updateVisibility();resized();startTimerHz(30);
}'''

with open(r'C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\Source\PluginEditor.cpp', 'w', encoding='utf-8') as f:
    f.write(content)
print('PluginEditor.cpp constructor with static bins written')