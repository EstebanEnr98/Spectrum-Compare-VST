#include "../Source/PluginProcessor.h"
#define private public
#include "../Source/PluginEditor.h"
#undef private
#include <cassert>
#include <cmath>
#include <iostream>
float run(double sr,int channelId,float left,float right){SpectrumProcessor p;p.setUiSetting("channel",channelId);p.setUiSetting("detail",3);p.setUiSetting("mode",3);p.prepareToPlay(sr,256);SpectrumEditor e(p);juce::MidiBuffer m;int blocks=int((sr*.8)/256);for(int j=0;j<blocks;++j){juce::AudioBuffer<float>b(2,256);for(int i=0;i<256;++i){float v=std::sin(2*juce::MathConstants<double>::pi*1000*(j*256+i)/sr);b.setSample(0,i,v*left);b.setSample(1,i,v*right);}float a=b.getSample(0,5),z=b.getSample(1,5);p.processBlock(b,m);assert(a==b.getSample(0,5)&&z==b.getSample(1,5));if(j%8==7)e.timerCallback();}int count,first;float div;e.getBandLayout(count,first,div);int idx=-first;assert(idx>=0&&idx<count);return e.bandPeak[size_t(idx)];}
int main(){juce::ScopedJuceInitialiser_GUI init;for(double sr:{44100.,48000.,96000.}){float stereo=run(sr,4,.1,.1),mono=run(sr,1,.1,.1),side=run(sr,5,.1,.1);float antiMono=run(sr,1,.1,-.1),antiSide=run(sr,5,.1,-.1),antiStereo=run(sr,4,.1,-.1),leftStereo=run(sr,4,.1,0);std::cout<<sr<<" stereo "<<stereo<<" mono "<<mono<<" side "<<side<<" antiphase mono "<<antiMono<<" side "<<antiSide<<" stereo "<<antiStereo<<" L-only stereo "<<leftStereo<<"\n";assert(std::abs(stereo+20)<.3&&std::abs(mono+20)<.3&&side<=-119&&antiMono<=-119&&std::abs(antiSide+20)<.3&&std::abs(antiStereo+20)<.3&&std::abs(leftStereo+23.0103)<.3);}
 SpectrumProcessor p;p.prepareToPlay(48000,2048);p.analysisChannel.store(0);juce::MidiBuffer m;juce::AudioBuffer<float>b(2,2048);b.clear();p.processBlock(b,m);p.analysisChannel.store(4);p.processBlock(b,m);std::array<float,2048>x{};bool valid=true;assert(p.popFFT(x,nullptr,nullptr,nullptr,&valid)&&!valid);assert(p.popFFT(x,nullptr,nullptr,nullptr,&valid)&&valid);std::cout<<"OK modos hasta espectro, audio intacto y descarte de cola anterior\n";}
