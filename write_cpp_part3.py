# Append the timerCallback and remaining methods
content = '''
void SpectrumEditor::timerCallback(){
 initBinState();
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

  double sr=processor.currentSampleRate();
  const float fftSize = (float)SpectrumProcessor::size;
  const float hop = (float)SpectrumProcessor::hop;
  const float hopSec = hop / sr;
  const float winGain = 0.5f;
  const float norm = 2.0f / (fftSize * winGain);

  static const float attackMsForMode[3] = { 60.0f, 20.0f, 5.0f };
  int modeIdx = juce::jlimit(0, 2, mode.getSelectedId()-1);
  float attackMs = attackMsForMode[modeIdx];
  static const float releaseMsForRate[10] = { 5000, 1000, 500, 250, 4, 8, 16, 55, 50, 45 };
  int rateIdx = juce::jlimit(0, 9, rate.getSelectedId()-1);
  float releaseMs = releaseMsForRate[rateIdx];
  float averagingMs = 0.0f;

  float atkCoef  = (float)std::exp(std::log(0.1) * hopSec / (attackMs * 0.001f));
  float relCoef = (float)std::exp(std::log(0.1) * hopSec / (releaseMs * 0.001f));
  float avgCoef = 0.0f;
  if (averagingMs > 0.5f)
      avgCoef = (float)std::exp(std::log(0.1) * hopSec / (averagingMs * 0.001f));

  float tiltDbPerOct = tiltSlope();

  int h = hold.getSelectedId();
  double holdSec = h==2?0.25 : h==3?0.5 : h==4?1.0 : h==5?3.0 : h==6?10.0 : 1e9;
  double now = juce::Time::getMillisecondCounterHiRes() * 0.001;

  const int nBins = kNumBins;
  const float binWidth = (float)sr / fftSize;

  for (int k = 0; k < nBins; ++k) {
      float mag = d[(size_t)k] * norm;
      float db = 20.0f * std::log10(mag + 1e-9f);
      float freq = k * binWidth;
      if (freq > 0.0f && tiltDbPerOct != 0.0f)
          db += tiltDbPerOct * std::log2(freq / 1000.0f);

      if (avgCoef > 0.0f)
          s_binAveraged[k] = avgCoef * s_binAveraged[k] + (1.0f - avgCoef) * db;
      else
          s_binAveraged[k] = db;

      float target = s_binAveraged[k];
      float atkRelCoef = target > s_binSmoothed[k] ? atkCoef : relCoef;
      s_binSmoothed[k] = atkRelCoef * s_binSmoothed[k] + (1.0f - atkRelCoef) * target;

      if (s_binSmoothed[k] > s_binPeak[k])
          s_binPeak[k] = s_binSmoothed[k];
      else
          s_binPeak[k] -= 0.5f;

      s_binPower[k] = std::max(s_binSmoothed[k], s_binPeak[k]);

      if (h != 1 && (s_binPower[k] >= s_binHeld[k] || now > s_binHeldUntil[k])) {
          s_binHeld[k] = s_binPower[k];
          s_binHeldUntil[k] = now + holdSec;
      }

      if (hasReference) {
          float rmag = refD[(size_t)k] * norm;
          float rdb = 20.0f * std::log10(rmag + 1e-9f);
          if (freq > 0.0f && tiltDbPerOct != 0.0f)
              rdb += tiltDbPerOct * std::log2(freq / 1000.0f);

          if (avgCoef > 0.0f)
              s_refBinAveraged[k] = avgCoef * s_refBinAveraged[k] + (1.0f - avgCoef) * rdb;
          else
              s_refBinAveraged[k] = rdb;

          float rtarget = s_refBinAveraged[k];
          float rAtkRelCoef = rtarget > s_refBinSmoothed[k] ? atkCoef : relCoef;
          s_refBinSmoothed[k] = rAtkRelCoef * s_refBinSmoothed[k] + (1.0f - rAtkRelCoef) * rtarget;

          if (s_refBinSmoothed[k] > s_refBinPeak[k])
              s_refBinPeak[k] = s_refBinSmoothed[k];
          else
              s_refBinPeak[k] -= 0.5f;

          s_refBinPower[k] = std::max(s_refBinSmoothed[k], s_refBinPeak[k]);

          if (h != 1 && (s_refBinPower[k] >= s_refBinHeld[k] || now > s_refBinHeldUntil[k])) {
              s_refBinHeld[k] = s_refBinPower[k];
              s_refBinHeldUntil[k] = now + holdSec;
          }
      }
  }

  for(int i=0;i<count;++i){
   float low,high;getBandEdges(i,count,first,divisions,low,high);
   if(low>=sr*0.5){
    bandPeak[i]=-200; bandPower[i]=-200; bandSmoothed[i]=-200; bandAveraged[i]=-200; bandHeld[i]=-200;
    if(hasReference){ referenceBandPeak[i]=-200; referenceBandPower[i]=-200; referenceBandSmoothed[i]=-200; }
    continue;
   }

   int startBin = (int)std::ceil(low / binWidth);
   int endBin = (int)std::floor(high / binWidth);
   startBin = juce::jlimit(0, nBins - 1, startBin);
   endBin = juce::jlimit(0, nBins - 1, endBin);

   double bandPowerSum = 0.0;
   for (int k = startBin; k <= endBin; ++k)
       bandPowerSum += std::pow(10.0, s_binPower[k] / 10.0);
   float db = (bandPowerSum > 0.0) ? (float)(10.0 * std::log10(bandPowerSum + 1e-12)) : -200.0f;
   bandPower[i] = db;

   float bandPeakDb = -200.0f;
   for (int k = startBin; k <= endBin; ++k)
       if (s_binPeak[k] > bandPeakDb) bandPeakDb = s_binPeak[k];
   bandPeak[i] = bandPeakDb;

   double bandSmoothedSum = 0.0;
   for (int k = startBin; k <= endBin; ++k)
       bandSmoothedSum += std::pow(10.0, s_binSmoothed[k] / 10.0);
   bandSmoothed[i] = (bandSmoothedSum > 0.0) ? (float)(10.0 * std::log10(bandSmoothedSum + 1e-12)) : -200.0f;

   if (h != 1 && (db >= bandHeld[i] || now > bandHeldUntil[i])) {
       bandHeld[i] = db;
       bandHeldUntil[i] = now + holdSec;
   }

   if(hasReference){
    double rBandPowerSum = 0.0;
    for (int k = startBin; k <= endBin; ++k)
        rBandPowerSum += std::pow(10.0, s_refBinPower[k] / 10.0);
    float rdb = (rBandPowerSum > 0.0) ? (float)(10.0 * std::log10(rBandPowerSum + 1e-12)) : -200.0f;
    referenceBandPower[i] = rdb;

    float rBandPeakDb = -200.0f;
    for (int k = startBin; k <= endBin; ++k)
        if (s_refBinPeak[k] > rBandPeakDb) rBandPeakDb = s_refBinPeak[k];
    referenceBandPeak[i] = rBandPeakDb;

    double rBandSmoothedSum = 0.0;
    for (int k = startBin; k <= endBin; ++k)
        rBandSmoothedSum += std::pow(10.0, s_refBinSmoothed[k] / 10.0);
    referenceBandSmoothed[i] = (rBandSmoothedSum > 0.0) ? (float)(10.0 * std::log10(rBandSmoothedSum + 1e-12)) : -200.0f;
   }
  }
 }
 diagnosticLastCallbackMs=juce::Time::getMillisecondCounterHiRes()-diagnosticStartMs;
 diagnosticMaxCallbackMs=std::max(diagnosticMaxCallbackMs,diagnosticLastCallbackMs);
 repaint();
}

void SpectrumEditor::addBubble(){checkpointBubbles();bubbles.push_back({genre.getText(),element.getText(),1000.f,-30.f});saveBubbles();repaint();}
void SpectrumEditor::mouseDown(const juce::MouseEvent& e){dragRecorded=false;inspecting=false;dragging=-1;for(int i=int(bubbles.size())-1;i>=0;--i){auto& b=bubbles[(size_t)i];if(b.genre==genre.getText() && juce::Point<float>(juce::jlimit(graph.getX()+52.f,graph.getRight()-52.f,xForHz(b.hz)),yForDb(b.db+float(displayGain.getValue()))).getDistanceFrom(e.position)<28){dragging=i;break;}}if(dragging<0 && graph.contains(e.position)){inspecting=true;inspectPoint=e.position;repaint();}}
void SpectrumEditor::mouseDrag(const juce::MouseEvent& e){if(dragging<0){if(inspecting){inspectPoint=e.position;repaint();}return;}if(!dragRecorded){checkpointBubbles();dragRecorded=true;}auto& b=bubbles[(size_t)dragging];float x=juce::jlimit(0.f,1.f,(e.position.x-graph.getX())/graph.getWidth());float y=juce::jlimit(0.f,1.f,(graph.getBottom()-e.position.y)/graph.getHeight());b.hz=lowHz()*std::pow(highHz()/lowHz(),x);b.db=topDb()-rangeDb()+y*rangeDb()-float(displayGain.getValue());saveBubbles();repaint();}
void SpectrumEditor::mouseUp(const juce::MouseEvent&){dragging=-1;dragRecorded=false;inspecting=false;repaint();}
void SpectrumEditor::updateUndoButtons(){undoButton.setEnabled(!undoHistory.empty());redoButton.setEnabled(!redoHistory.empty());}
void SpectrumEditor::checkpointBubbles(){if(undoHistory.size()>=100)undoHistory.erase(undoHistory.begin());undoHistory.push_back(bubbles);redoHistory.clear();updateUndoButtons();}
void SpectrumEditor::undoBubbles(){if(undoHistory.empty())return;redoHistory.push_back(bubbles);bubbles=std::move(undoHistory.back());undoHistory.pop_back();dragging=-1;saveBubbles();updateUndoButtons();repaint();}
void SpectrumEditor::redoBubbles(){if(redoHistory.empty())return;undoHistory.push_back(bubbles);bubbles=std::move(redoHistory.back());redoHistory.pop_back();dragging=-1;saveBubbles();updateUndoButtons();repaint();}
void SpectrumEditor::saveBubbles(){processor.preset.removeAllChildren(nullptr);for(auto& b:bubbles){juce::ValueTree n("Bubble");n.setProperty("genre",b.genre,nullptr);n.setProperty("name",b.name,nullptr);n.setProperty("hz",b.hz,nullptr);n.setProperty("db",b.db,nullptr);processor.preset.addChild(n,-1,nullptr);}}
void SpectrumEditor::loadBubbles(){bubbles.clear();for(auto n:processor.preset)bubbles.push_back({n["genre"].toString(),n["name"].toString(),float(n["hz"]),float(n["db"])});}
void SpectrumEditor::reportPresetResult(const juce::Result& result){if(result.failed())juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Presets personales",result.getErrorMessage());}
void SpectrumEditor::refreshCustomPresets(int selection){songs.clear(juce::dontSendNotification);songs.addItem("Sin preset",1);for(int i=0;i<int(songPresets.size());++i)songs.addItem(songPresets[(size_t)i].name,i+2);for(int i=0;i<customPresets.size();++i)songs.addItem(customPresets.get(i)["name"].toString()+" (personal)",10000+i);if(songs.indexOfItemId(selection)>=0)songs.setSelectedId(selection,juce::dontSendNotification);}
juce::ValueTree SpectrumEditor::captureUserPreset()const{juce::ValueTree content("PresetContent");content.addChild(processor.preset.createCopy(),-1,nullptr);content.setProperty("bubbleGain",displayGain.getValue(),nullptr);content.setProperty("genre",genre.getSelectedId(),nullptr);content.setProperty("element",element.getSelectedId(),nullptr);content.setProperty("anchor",anchor.getSelectedId(),nullptr);int id=songs.getSelectedId();if(id>=10000){auto item=customPresets.get(id-10000);auto previous=item.getChildWithName("PresetContent");id=int(previous.getProperty("baseSong",1));}content.setProperty("baseSong",id,nullptr);return content;}
void SpectrumEditor::loadUserPreset(int index){auto v=customPresets.get(index).getChildWithName("PresetContent");if(!v.isValid()){status.setText("Preset personal invalido",juce::dontSendNotification);return;}auto bubbleTree=v.getChildWithName("Preset");if(!bubbleTree.isValid())return;checkpointBubbles();processor.preset=bubbleTree.createCopy();loadBubbles();genre.setSelectedId(int(v.getProperty("genre",1)),juce::sendNotificationSync);element.setSelectedId(int(v.getProperty("element",1)),juce::sendNotificationSync);anchor.setSelectedId(int(v.getProperty("anchor",3)),juce::sendNotificationSync);displayGain.setValue(double(v.getProperty("bubbleGain",0)),juce::sendNotificationSync);status.setText("Preset personal cargado; guarda los cambios con ...",juce::dontSendNotification);repaint();}
void SpectrumEditor::promptPresetName(bool rename){if(!customLibraryReady)return;int index=songs.getSelectedId()-10000;if(rename&&!juce::isPositiveAndBelow(index,customPresets.size()))return;auto* dialog=new juce::AlertWindow(rename?"Renombrar preset":"Crear preset personal","Escribi un nombre para el preset.",juce::MessageBoxIconType::NoIcon);dialog->addTextEditor("name",rename?customPresets.get(index)["name"].toString():juce::String(),"Nombre");dialog->addButton("Guardar",1,juce::KeyPress(juce::KeyPress::returnKey));dialog->addButton("Cancelar",0,juce::KeyPress(juce::KeyPress::escapeKey));juce::Component::SafePointer<SpectrumEditor> safe(this);juce::Component::SafePointer<juce::AlertWindow> safeDialog(dialog);dialog->enterModalState(true,juce::ModalCallbackFunction::create([safe,safeDialog,rename,index](int result){if(result!=1||!safe||!safeDialog)return;auto name=safeDialog->getTextEditorContents("name");auto response=rename?safe->customPresets.rename(index,name):safe->customPresets.add(name,safe->captureUserPreset());if(response.failed()){safe->reportPresetResult(response);return;}int id=10000+(rename?index:safe->customPresets.size()-1);safe->refreshCustomPresets(id);safe->processor.setUiSetting("songs",id);safe->status.setText("Preset personal guardado",juce::dontSendNotification);safe->repaint();}),true);}
void SpectrumEditor::showPresetMenu(){juce::PopupMenu menu;int index=songs.getSelectedId()-10000;bool personal=juce::isPositiveAndBelow(index,customPresets.size());menu.addItem(1,"Crear preset personal...",customLibraryReady);menu.addItem(2,"Sobrescribir preset personal",customLibraryReady&&personal);menu.addItem(3,"Renombrar preset personal...",customLibraryReady&&personal);juce::Component::SafePointer<SpectrumEditor> safe(this);menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetActions),[safe,index](int choice){if(!safe)return;if(choice==1)safe->promptPresetName(false);else if(choice==3)safe->promptPresetName(true);else if(choice==2){juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon,"Sobrescribir preset","Se guardaran las burbujas y ajustes actuales en el preset seleccionado.","Sobrescribir","Cancelar",safe.getComponent(),juce::ModalCallbackFunction::create([safe,index](int result){if(!safe||result!=1)return;auto response=safe->customPresets.overwrite(index,safe->captureUserPreset());safe->reportPresetResult(response);if(response.wasOk())safe->status.setText("Preset personal actualizado",juce::dontSendNotification);}));}});
'''

with open(r'C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\Source\PluginEditor.cpp', 'a', encoding='utf-8') as f:
    f.write(content)
print('PluginEditor.cpp part 3 (timerCallback and remaining) appended')