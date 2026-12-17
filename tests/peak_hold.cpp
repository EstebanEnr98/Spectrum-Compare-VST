#ifdef NDEBUG
#undef NDEBUG
#endif
#if defined(_MSC_VER)
#pragma comment(linker, "/STACK:67108864")
#endif
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cassert>
#include <cmath>
#include <iostream>
int main() {
 juce::ScopedJuceInitialiser_GUI gui;
 for (int channels : {1, 2}) for (int block : {64, 512, 2048}) {
  SpectrumProcessor p; auto layout=p.getBusesLayout(); auto set=channels==1?juce::AudioChannelSet::mono():juce::AudioChannelSet::stereo();
  layout.inputBuses.set(0,set); layout.outputBuses.set(0,set); assert(p.setBusesLayout(layout)); p.prepareToPlay(48000,block); SignalMeter meter(p);
  juce::MidiBuffer midi; juce::AudioBuffer<float> b(channels,block); b.clear(); const float value=std::pow(10.f,-1.7f/20.f); b.setSample(channels-1,3,-value); p.processBlock(b,midi);
  for(int i=0;i<48000/block;++i){b.clear(); p.processBlock(b,midi);}
  float held1=juce::Decibels::gainToDecibels(p.meterPeakMax.load()); assert(std::abs(held1+1.7f)<0.1f);
  for(int i=0;i<48000/block;++i){b.clear(); p.processBlock(b,midi);}
  float held2=juce::Decibels::gainToDecibels(p.meterPeakMax.load()); assert(std::abs(held2+19.7f)<1.0f);
  assert(p.meterPeak.load()<0.01f); assert(p.meterTruePeakMax.load()>0.0f);
  meter.updateValues(); assert(std::abs(meter.peakDb+1.7f)<0.001f); assert(std::abs(meter.livePeakDb+1.7f)<0.001f);
  p.resetMeterPeaks.store(true); b.clear(); p.processBlock(b,midi); assert(p.meterPeakMax.load()==0.f); assert(p.meterTruePeakMax.load()==0.f);
  b.clear(); b.setSample(0,2,0.25f); p.processBlock(b,midi); assert(std::abs(p.meterPeakMax.load()-0.25f)<1.e-6f);
  std::cout << "channels=" << channels << " block=" << block << " timed hold, 18 dB/s decay, reset, retrigger OK\n";
 }
 {
  SpectrumProcessor p; p.prepareToPlay(48000,4800); juce::MidiBuffer midi; juce::AudioBuffer<float> b(2,4800);
  for (int c=0;c<2;++c) for (int i=0;i<4800;++i) b.setSample(c,i,1.f);
  p.processBlock(b,midi); b.clear(); p.processBlock(b,midi); p.processBlock(b,midi);
  assert(std::abs(p.meterRms.load()-std::sqrt(1.f/3.f))<0.0001f); assert(p.meterLufs.load()==-120.f);
  p.processBlock(b,midi); assert(p.meterRms.load()<0.0001f); assert(p.meterLufs.load()>-120.f); assert(p.meterLufsShort.load()<=-119.f);
  std::cout<<"RMS window 300 ms and independent LUFS M 400 ms OK\n";
 }
 {
  for(int rate : {44100,48000,96000}) {
   SpectrumProcessor p; p.prepareToPlay(rate,512); juce::MidiBuffer midi;
   for(int off=0;off<4*rate;off+=512){int n=std::min(512,4*rate-off);juce::AudioBuffer<float>b(2,n);for(int i=0;i<n;++i){float x=float(0.1*std::sin(2.0*juce::MathConstants<double>::pi*1000.0*(off+i)/rate));b.setSample(0,i,x);b.setSample(1,i,x);}p.processBlock(b,midi);}
   float rms=juce::Decibels::gainToDecibels(p.meterRms.load());
   assert(std::abs(rms+23.0103f)<0.11f);assert(std::abs(p.meterLufs.load()+20.f)<0.2f);assert(std::abs(p.meterLufsShort.load()+20.f)<0.2f);
   std::cout<<"rate="<<rate<<" RMS="<<rms<<" LUFS M="<<p.meterLufs.load()<<" LUFS S="<<p.meterLufsShort.load()<<" TP="<<juce::Decibels::gainToDecibels(p.meterTruePeak.load())<<"\n";
  }
 }
 {
  SpectrumProcessor p; p.prepareToPlay(48000,512); juce::MidiBuffer midi;
  for(int off=0;off<48000;off+=512){int n=std::min(512,48000-off);juce::AudioBuffer<float>b(2,n);for(int j=0;j<n;++j){float x=float(.1*std::sin(2*juce::MathConstants<double>::pi*12000*(off+j)/48000+juce::MathConstants<double>::pi/4));b.setSample(0,j,x);b.setSample(1,j,x);}p.processBlock(b,midi);}
  float sp=juce::Decibels::gainToDecibels(p.meterPeakMax.load()), tp=juce::Decibels::gainToDecibels(p.meterTruePeakMax.load());
  std::cout<<"12 kHz phase 45: sample="<<sp<<" dBFS TP="<<tp<<" dBTP\n";assert(std::abs(sp+23.0103f)<0.02f);assert(std::abs(tp+20.f)<0.2f);
 }
 {
  MeterBallistics model; model.advance(-2.f,0.02); assert(std::abs(model.held+2.f)<0.001f);
  model.advance(-22.f,0.1); float expected=-2.f+float((1-std::exp(-0.1/0.16))*(-20));
  assert(std::abs(model.bar-expected)<0.0001f); assert(std::abs(model.held+2.f)<0.001f);
  for(int j=0;j<10;++j)model.advance(-100.f,0.1);
  assert(model.held<-2.f && model.held>-6.f); std::cout<<"UI ballistic attack/release and timed peak verified\n";
 }
 {
  for(int n : {64,512,2048}){
   SpectrumProcessor p;p.prepareToPlay(48000,n);juce::MidiBuffer midi; const int total=14400; double sum=0;
   for(int pos=0;pos<total;pos+=n){int len=std::min(n,total-pos);juce::AudioBuffer<float>b(2,len);for(int j=0;j<len;++j){int k=pos+j;float v=k<480?float(0.8*std::sin(2*juce::MathConstants<double>::pi*80*k/48000)*std::exp(-k/180.0)):0.f; b.setSample(0,j,v);b.setSample(1,j,v);sum+=double(v)*v;}p.processBlock(b,midi);}
   float expected=float(std::sqrt(sum/total));assert(std::abs(p.meterRms.load()-expected)<1e-5f);
   std::cout<<"kick-like RMS block "<<n<<" expected="<<expected<<" actual="<<p.meterRms.load()<<"\n";
  }
 }
}
