# Append the rest of PluginEditor.cpp methods
content = '''
void SpectrumEditor::applyAnalyzerProfile(int profileId){
 if(profileId!=1 && profileId!=2)return;
 const auto apply=[this](juce::ComboBox& box,const char* key,int id){
  box.setSelectedId(id,juce::sendNotificationSync);
  processor.setUiSetting(juce::Identifier(key),id);
 };
 apply(mode,"mode",3);
 apply(bands,"bands",2);
 apply(tilt,"tilt",1);
 apply(zoom,"zoom",1);
 if(profileId==1){
  apply(detail,"detail",1);
  apply(channel,"channel",1);
  apply(hold,"hold",3);
  apply(rate,"rate",2);
  apply(axis,"axis",1);
  status.setText("Logic: 63 bandas, Mono, Peak, 2 s, 11.8 dB/s",juce::dontSendNotification);
 }else{
  apply(detail,"detail",3);
  apply(channel,"channel",4);
  apply(hold,"hold",1);
  apply(rate,"rate",9);
  apply(top,"top",3);
  apply(range,"range",5);
  apply(axis,"axis",2);
  status.setText("T-Racks: 1/6, Estereo, Peak, hold off, 20 dB/s aprox.",juce::dontSendNotification);
 }
 infiniteByButton=false;
 frozen=false;signalMeter.frozen=false;freezeButton.setToggleState(false,juce::dontSendNotification);
 bandSignature=-1;resetBandState();repaint();
}

void SpectrumEditor::resetBandState(){
 for(int i=0;i<512;++i){
  bandPower[i]=0; bandPeak[i]=-120; referenceBandPower[i]=0; referenceBandPeak[i]=-120;
  referenceBandSmoothed[i]=-120; bandHeld[i]=-120; bandHeldUntil[i]=0;
  bandSmoothed[i]=-120; bandAveraged[i]=-120;
 }
}

void SpectrumEditor::getBandLayout(int& count,int& first,float& divisions)const{
 bool fractional=detail.getSelectedId()>=3;
 divisions=detail.getSelectedId()==4?1.f:detail.getSelectedId()==5?3.f:detail.getSelectedId()==6?12.f:6.f;
 const float bandAnchor=detail.getSelectedId()==3?987.7666f:1000.f;
 first=fractional?int(std::floor(divisions*std::log2(lowHz()/bandAnchor)+0.5f)):0;
 int last=fractional?int(std::floor(divisions*std::log2(highHz()/bandAnchor)+0.5f)):0;
 count=fractional?last-first+1:numBands();
 count=juce::jlimit(1,512,count);
}

void SpectrumEditor::getBandEdges(int index,int count,int first,float divisions,float& low,float& high)const{
 if(detail.getSelectedId()>=3){
  const float bandAnchor=detail.getSelectedId()==3?987.7666f:1000.f;
  low=bandAnchor*std::pow(2.f,(float(first+index)-0.5f)/divisions);
  high=bandAnchor*std::pow(2.f,(float(first+index)+0.5f)/divisions);
 }else{
  low=lowHz()*std::pow(highHz()/lowHz(),float(index)/count);
  high=lowHz()*std::pow(highHz()/lowHz(),float(index+1)/count);
 }
}

float SpectrumEditor::lowHz()const{return 16.f;}
float SpectrumEditor::highHz()const{return zoom.getSelectedId()==2?250.f:zoom.getSelectedId()==3?500.f:22000.f;}
float SpectrumEditor::tiltSlope()const {
    switch(tilt.getSelectedId()){
        case 2: return 3.f;
        case 3: return 4.5f;
        case 4: return 6.f;
        default: return 0.f;
    }
}
void SpectrumEditor::showSettingsMenu(){
 juce::PopupMenu menu;
 auto addOptions=[&menu](const juce::String& title,juce::ComboBox& box,int group){juce::PopupMenu sub;for(int i=0;i<box.getNumItems();++i){int id=box.getItemId(i);if(id>0)sub.addItem(group*1000+id,box.getItemText(i),true,box.getSelectedId()==id);}menu.addSubMenu(title,sub);};
 addOptions("Filtro / detalle",detail,1);addOptions("Canal",channel,2);addOptions("Rango de frecuencia",zoom,3);addOptions("Top",top,4);addOptions("Range",range,5);addOptions("Tilt visual",tilt,6);addOptions("Return rate",rate,7);addOptions("Peak hold",hold,8);addOptions("Etiquetas eje X",axis,9);addOptions("Altura del grafico",graphHeight,12);addOptions("Ancla relativa",anchor,14);addOptions("Cantidad de barras (normal)",bands,10);menu.addSeparator();menu.addItem(13001,"Estado de medicion");
 juce::Component::SafePointer<SpectrumEditor> safe(this);menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&settings),[safe](int choice){if(!safe||choice<=0)return;int group=choice/1000,id=choice%1000;if(group==13){auto& p=safe->processor;juce::String text=juce::String(kUiVersion)+"\\nModo: "+safe->mode.getText()+"\\nFiltro: "+safe->detail.getText()+"\\nCanal: "+safe->channel.getText()+"\\nTilt: "+safe->tilt.getText()+"\\nGanancia burbujas: "+juce::String(safe->displayGain.getValue(),1)+" dB\\nAltura: "+safe->graphHeight.getText()+"\\nFrecuencia de muestreo: "+juce::String(p.currentSampleRate(),0)+" Hz\\nPico de entrada (bloque actual): "+juce::String(juce::Decibels::gainToDecibels(p.peak.load(),-100.f),1)+" dBFS\\nA/B: "+(p.audition.load()?juce::String("B referencia"):juce::String("A mezcla"));text+="\\n\\nDiagnostico (aproximado):\\nCola actual: "+juce::String(1000.0*p.analysisQueueSamples()/std::max(1.0,p.currentSampleRate()),1)+" ms\\nMuestras descartadas del analisis desde prepareToPlay: "+juce::String(static_cast<juce::int64>(p.analysisDroppedSamples()))+"\\nUltimo callback del editor: "+juce::String(safe->diagnosticLastCallbackMs,1)+" ms\\nMayor callback desde abrir editor: "+juce::String(safe->diagnosticMaxCallbackMs,1)+" ms";juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::InfoIcon,"Estado de medicion",text);return;}juce::ComboBox* box=nullptr;switch(group){case 1:box=&safe->detail;break;case 2:box=&safe->channel;break;case 3:box=&safe->zoom;break;case 4:box=&safe->top;break;case 5:box=&safe->range;break;case 6:box=&safe->tilt;break;case 7:box=&safe->rate;break;case 8:box=&safe->hold;break;case 9:box=&safe->axis;break;case 10:box=&safe->bands;break;case 12:box=&safe->graphHeight;break;case 14:box=&safe->anchor;break;default:break;}if(box)box->setSelectedId(id,juce::sendNotificationSync);if(group==12)safe->resized();if(group==5 && id==5)safe->top.setSelectedId(3,juce::sendNotificationSync);safe->repaint();});
}
void SpectrumEditor::updateVisibility(){for(auto* c:{&analyzerProfile,&mode,&refs,&bands,&zoom})c->setVisible(!graphView);for(auto* c:{&hold,&top,&range,&rate,&tilt,&channel,&axis,&detail,&graphHeight,&anchor})c->setVisible(false);for(auto* c:{&load,&reset,&stereoButton,&monoButton,&sideButton})c->setVisible(!graphView);status.setVisible(!graphView);displayGain.setVisible(!graphView);}
void SpectrumEditor::setGraphView(bool b){graphView=b;updateVisibility();graphOnly.setTooltip(b?"Salir de vista de grafico":"Vista de grafico");resized();repaint();}
void SpectrumEditor::resized(){auto all=getLocalBounds();signalMeter.setBounds(getWidth()-82,65,72,(graphView?getHeight():getHeight()-255)-105);graphOnly.setBounds(getWidth()-41,5,36,34);settings.setBounds(getWidth()-81,5,36,34);undoButton.setBounds(5,7,30,30);redoButton.setBounds(38,7,30,30);add.setBounds(73,7,82,30);clear.setBounds(159,7,68,30);freezeButton.setBounds(233,5,36,34);overlayButton.setBounds(272,5,36,34);auto presetSpace=juce::Rectangle<int>(487,7,getWidth()-574,30);genre.setBounds(315,7,82,30);element.setBounds(401,7,82,30);presetActions.setBounds(presetSpace.removeFromRight(30));presetPrev.setBounds(presetSpace.removeFromLeft(30));presetNext.setBounds(presetSpace.removeFromRight(30));songs.setBounds(presetSpace);if(graphView){graph=all.toFloat().withTrimmedLeft(54).withTrimmedRight(96).withTrimmedTop(65).withTrimmedBottom(38);graph=graph.withHeight(juce::jmin(graph.getHeight()+30.f,graph.getHeight()*float(graphHeight.getText().upToFirstOccurrenceOf(" %",false,false).getDoubleValue()/100.0));ab.setBounds(int(graph.getX()+7),int(graph.getBottom()-38),88,30);return;}auto bottom=all.removeFromBottom(255);graph=all.toFloat().withTrimmedLeft(54).withTrimmedRight(96).withTrimmedTop(65).withTrimmedBottom(39);graph=graph.withHeight(juce::jmin(graph.getHeight()+30.f,graph.getHeight()*float(graphHeight.getText().upToFirstOccurrenceOf(" %",false,false).getDoubleValue()/100.0));auto row=bottom.reduced(25,8);auto r1=row.removeFromTop(30);load.setBounds(r1.removeFromLeft(135).reduced(2));refs.setBounds(r1.removeFromLeft(155).reduced(2));ab.setBounds(r1.removeFromLeft(100).reduced(2));analyzerProfile.setBounds(r1.removeFromLeft(125).reduced(2));status.setBounds(r1.reduced(5,0));row.removeFromTop(19);auto r2=row.removeFromTop(32);mode.setBounds(r2.removeFromLeft(125).reduced(3));bands.setBounds(r2.removeFromLeft(100).reduced(3));reset.setBounds(r2.removeFromLeft(80).reduced(3));row.removeFromTop(20);auto r3=row.removeFromTop(32);stereoButton.setBounds(r3.removeFromLeft(83).reduced(2));monoButton.setBounds(r3.removeFromLeft(68).reduced(2));sideButton.setBounds(r3.removeFromLeft(68).reduced(2));zoom.setBounds(r3.removeFromLeft(160).reduced(3));row.removeFromTop(20);auto r4=row.removeFromTop(32);displayGain.setBounds(r4.removeFromLeft(215).reduced(3));row.removeFromTop(20);auto r5=row.removeFromTop(32);channel.setBounds(r5.removeFromLeft(155).reduced(3));hold.setBounds(r5.removeFromLeft(100).reduced(3));rate.setBounds(r5.removeFromLeft(110).reduced(3));axis.setBounds(r5.removeFromLeft(100).reduced(3));detail.setBounds(r5.removeFromLeft(125).reduced(3));row.removeFromTop(20);auto r6=row.removeFromTop(32);top.setBounds(r6.removeFromLeft(100).reduced(3));range.setBounds(r6.removeFromLeft(100).reduced(3));tilt.setBounds(r6.removeFromLeft(150).reduced(3));}
float SpectrumEditor::xForHz(float hz)const{return graph.getX()+graph.getWidth()*std::log(juce::jlimit(lowHz(),highHz(),hz)/lowHz())/std::log(highHz()/lowHz());}
float SpectrumEditor::yForDb(float db)const{return graph.getBottom()-graph.getHeight()*juce::jlimit(0.f,1.f,(db-(topDb()-rangeDb()))/rangeDb());}
void SpectrumEditor::paint(juce::Graphics& g){g.fillAll(juce::Colour(0xff1c2733));auto panel=graphView?juce::Rectangle<int>():getLocalBounds().removeFromBottom(255);juce::ColourGradient grad(juce::Colour(0xff31465b),0,float(panel.getY()),juce::Colour(0xff283d50),0,float(panel.getBottom()),false);g.setGradientFill(grad);g.fillRect(panel);g.setColour(juce::Colour(0xff263746));g.fillRect(0,0,getWidth(),44);g.setColour(juce::Colour(0xff425365));g.drawHorizontalLine(43,0.f,float(getWidth()));g.setColour(juce::Colour(0xff64717a));g.setFont(11.f);g.drawText(kUiVersion,getWidth()-160,46,148,16,juce::Justification::centredRight);g.setColour(juce::Colour(0xff91a4b4));g.setFont(14.f);
 auto label=[&](juce::Component& c,juce::String text){if(graphView || !c.isVisible())return;auto b=c.getBounds();g.drawText(text,b.getX(),b.getY()-17,b.getWidth(),16,juce::Justification::centred);};label(mode,"Mode");label(bands,"Analyzer Bands");label(rate,"Return Rate");label(hold,"Peak Hold");label(top,"Top");label(range,"Range");label(tilt,"Tilt visual");label(channel,"Canal");label(axis,"Eje X");label(anchor,"Ancla relativa");label(zoom,"Rango frecuencias");label(detail,"Filtro / detalle");label(displayGain,"Ganancia burbujas");
 g.setColour(juce::Colour(0xff1b2631));g.fillRect(graph.expanded(0,1));g.setFont(12.f);float lo=topDb()-rangeDb();for(float d=std::ceil(lo/5)*5;d<=topDb();d+=5){float y=yForDb(d);g.setColour(d==0?juce::Colour(0xff46525c):juce::Colour(0xff303b44));g.drawHorizontalLine(int(y),graph.getX(),graph.getRight());g.setColour(juce::Colour(0xff8799a7));g.drawText(juce::String(int(d)),5,int(y-7),int(graph.getX()-14),14,juce::Justification::right);}
 if(range.getSelectedId()==5){g.setColour(juce::Colour(0xff64717a));for(float d=std::ceil(lo/2.5f)*2.5f;d<=topDb();d+=2.5f){if(std::abs(std::remainder(d,5.f))<0.01f)continue;float y=yForDb(d);g.drawHorizontalLine(int(y),graph.getX(),graph.getX()+9.f);}
 g.setColour(juce::Colour(0xffa8b9c3));g.setFont(12.f);g.drawText("dB",15,int(graph.getY()-20),28,18,juce::Justification::left);
 g.setFont(12.f);std::vector<float> ticks;if(axis.getSelectedId()==2)ticks={20.f,30.f,50.f,70.f,100.f,200.f,300.f,500.f,700.f,1000.f,2000.f,3000.f,5000.f,7000.f,10000.f,20000.f};else if(zoom.getSelectedId()==1)ticks={16.f,31.25f,62.5f,125.f,250.f,500.f,1000.f,2000.f,4000.f,8000.f,16000.f};else ticks={16.f,20.f,31.25f,40.f,50.f,62.5f,80.f,100.f,125.f,160.f,200.f,250.f,315.f,400.f,500.f};for(float hz:ticks){if(hz>highHz()||hz<lowHz())continue;float x=xForHz(hz);juce::String text=hz>=1000?juce::String(int(hz/1000))+" k":juce::String(int(hz));g.setColour(juce::Colour(0xff8598a6));g.drawText(text,int(x-18),int(graph.getBottom()+8),40,16,juce::Justification::centred);}
 bool sixth=detail.getSelectedId()>=3;int count,firstBand;float divisions;getBandLayout(count,firstBand,divisions);float slot=graph.getWidth()/count;int md=mode.getSelectedId();
 const float tiltDbPerOct = tiltSlope();
 for(int i=0;i<count;++i){float low,high;getBandEdges(i,count,firstBand,divisions,low,high);float center=std::sqrt(low*high);float tiltOffset=tiltDbPerOct*std::log2(center/1000.f);float rmsDb=bandSmoothed[i]+tiltOffset;float pkDb=bandPeak[i]+tiltOffset;float v=md==3?pkDb:rmsDb;float x=sixth?xForHz(low)+0.6f:graph.getX()+i*slot+0.6f;float barWidth=sixth?xForHz(high)-xForHz(low):slot;float y=yForDb(v);g.setColour(juce::Colour(0xff6da8d0));g.fillRect(x,y,std::max(1.f,barWidth-1.2f),graph.getBottom()-y);if(md==4){float py=yForDb(pkDb);g.setColour(juce::Colour(0xffc0e5f7));g.fillRect(x,py,std::max(1.f,barWidth-1.2f),2.f);}if(hold.getSelectedId()!=1){float hy=yForDb(bandHeld[i]+tiltOffset);g.setColour(juce::Colour(0xffd7edf8));g.fillRect(x,hy,std::max(1.f,barWidth-1.2f),2.f);}}
 if(overlayEnabled && processor.referenceCount()>0){juce::Path path;bool first=true;for(int i=0;i<count;++i){float low,high;getBandEdges(i,count,firstBand,divisions,low,high);float hz=std::sqrt(low*high);float offset=tiltDbPerOct*std::log2(hz/1000.f);float db=(md==3?referenceBandPower[i]:referenceBandSmoothed[i])+offset;float x=xForHz(hz),y=yForDb(db);if(first){path.startNewSubPath(x,y);first=false;}else path.lineTo(x,y);}g.setColour(juce::Colour(0xffddb766));g.strokePath(path,juce::PathStrokeType(1.2f));}
 std::vector<juce::Rectangle<float>> placedPresetLabels;
 auto placePresetLabel=[&](float center,float y){
  float initial=juce::jlimit(graph.getX()+52.f,graph.getRight()-52.f,center);
  for(int step=0;step<12;++step){int direction=step%2?1:-1;float offset=step==0?0.f:direction*float((step+1)/2)*104.f;float x=juce::jlimit(graph.getX()+52.f,graph.getRight()-52.f,initial+offset);juce::Rectangle<float> rect(x-50,y-17,100,34);bool overlap=false;for(const auto& used:placedPresetLabels)if(rect.expanded(2).intersects(used)){overlap=true;break;}if(!overlap){placedPresetLabels.push_back(rect);return x;}}
  placedPresetLabels.emplace_back(initial-50,y-17,100,34);return initial;
 };
 int selectedPreset=songs.getSelectedId();if(selectedPreset>=10000)selectedPreset=int(customPresets.get(selectedPreset-10000).getChildWithName("PresetContent").getProperty("baseSong",1));int songIndex=selectedPreset-2;if(songIndex>=0 && songIndex<int(songPresets.size())){auto& song=songPresets[(size_t)songIndex];float base=song.type=="Relativo al mas alto"?float((anchor.getSelectedId()-1)*5-20):0.f;for(const auto& m:song.marks){if(m.high<lowHz()||m.low>highHz())continue;float db=m.db+base+float(displayGain.getValue());if(db<topDb()-rangeDb() || db>topDb())continue;float x1=xForHz(m.low),x2=xForHz(m.high),y=yForDb(db);g.setColour(juce::Colour(0x8851d8ae));g.drawHorizontalLine(int(y),x1,x2);float x=placePresetLabel((x1+x2)*0.5f,y);g.drawHorizontalLine(int(y),std::min(x,(x1+x2)*0.5f),std::max(x,(x1+x2)*0.5f));g.fillRoundedRectangle(x-50,y-17,100,34,8);g.setColour(juce::Colours::white);g.setFont(10.f);g.drawText(m.name,int(x-48),int(y-16),96,16,juce::Justification::centred,true);g.setFont(9.f);g.drawText(juce::String(int(std::round(m.low)))+" - "+juce::String(int(std::round(m.high)))+" Hz",int(x-48),int(y),96,15,juce::Justification::centred,true);}}
 for(auto& b:bubbles){if(b.genre!=genre.getText())continue;float db=b.db+float(displayGain.getValue());if(db<topDb()-rangeDb()||db>topDb())continue;float x=juce::jlimit(graph.getX()+52.f,graph.getRight()-52.f,xForHz(b.hz)),y=yForDb(db);g.setColour(juce::Colour(0x9958c9b4));g.fillRoundedRectangle(x-50,y-17,100,34,8);g.setColour(juce::Colours::white);g.setFont(10.f);g.drawText(b.name,int(x-48),int(y-16),96,16,juce::Justification::centred,true);g.setFont(9.f);g.drawText(juce::String(int(std::round(b.hz)))+" Hz",int(x-48),int(y),96,15,juce::Justification::centred,true);}
 if(inspecting && graph.contains(inspectPoint)){
  float fraction=juce::jlimit(0.f,1.f,(inspectPoint.x-graph.getX())/graph.getWidth());
  float hz=lowHz()*std::pow(highHz()/lowHz(),fraction);int selected=-1;float low=0,high=0;
  for(int i=0;i<count;++i){getBandEdges(i,count,firstBand,divisions,low,high);if(hz>=low && hz<=high){selected=i;break;}}
  if(selected>=0){float center=std::sqrt(low*high);float tiltOffset=tiltDbPerOct*std::log2(center/1000.f);float db=(md==3?bandPeak[selected]:bandSmoothed[selected])+tiltOffset;
   double midi=69.0+12.0*std::log2(hz/440.0);int rounded=int(std::round(midi)), cents=int(std::round((midi-rounded)*100));const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};int pc=((rounded%12)+12)%12;juce::String note=juce::String(names[pc])+juce::String(int(std::floor(rounded/12.0))-1)+" "+(cents>=0?"+":"")+juce::String(cents)+" cents";
   float refDb=-120.f;bool hasRef=overlayEnabled && processor.referenceCount()>0;if(hasRef)refDb=(md==3?referenceBandPower[selected]:referenceBandSmoothed[selected])+tiltDbPerOct*std::log2(hz/1000.f);
   float bx=juce::jlimit(graph.getX(),graph.getRight()-160.f,inspectPoint.x+12.f),by=juce::jlimit(graph.getY(),graph.getBottom()-110.f,inspectPoint.y+12.f);g.setColour(juce::Colour(0xee172a3c));g.fillRoundedRectangle(bx,by,160,110,7);g.setColour(juce::Colour(0xff7093aa));g.drawRoundedRectangle(bx,by,160,110,7,1);g.setColour(juce::Colours::white);g.setFont(13.f);g.drawText(juce::String(hz,1)+" Hz",int(bx+8),int(by+6),144,18,juce::Justification::centredLeft);g.setFont(11.f);g.drawText(note,int(bx+8),int(by+26),144,17,juce::Justification::centredLeft);g.drawText("Mezcla: "+juce::String(db,1)+" dB",int(bx+8),int(by+45),144,17,juce::Justification::centredLeft);if(hasRef){g.setColour(juce::Colour(0xffddb766));g.drawText("Referencia: "+juce::String(refDb,1)+" dB",int(bx+8),int(by+63),144,17,juce::Justification::centredLeft);}g.setColour(juce::Colour(0xff9bafbd));g.drawText("Banda "+juce::String(int(low))+"-"+juce::String(int(high))+" Hz",int(bx+8),int(by+84),144,17,juce::Justification::centredLeft);
  }
 }
'''

with open(r'C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\Source\PluginEditor.cpp', 'a', encoding='utf-8') as f:
    f.write(content)
print('PluginEditor.cpp part 2 (methods) appended')