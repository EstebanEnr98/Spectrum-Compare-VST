#include "../Source/PluginProcessor.h"
#include "../Source/SpectrumMath.h"
#include <cmath>
#include <iostream>
#include <vector>
#include <stdexcept>
int main(){
 constexpr int n=SpectrumProcessor::size, hop=SpectrumProcessor::hop, block=256;juce::MidiBuffer midi;int checks=0;
 for(double sr:{44100.,48000.,96000.}) for(double freq:{125.,250.,500.,1000.,2000.,4000.,8000.}) {
  SpectrumProcessor p;p.prepareToPlay(sr,block);p.analysisChannel.store(1);std::vector<float> original(n);std::array<float,n*2> transform{};int cursor=0,read=0;
  for(int offset=0;offset<n;offset+=block){juce::AudioBuffer<float> b(2,block);for(int i=0;i<block;++i){float x=float(.1*std::sin(2*juce::MathConstants<double>::pi*freq*(i+offset)/sr));b.setSample(0,i,x);b.setSample(1,i,-x);original[(size_t)(i+offset)]=x;}p.processBlock(b,midi);for(int i=0;i<block;++i){if(b.getSample(0,i)!=original[(size_t)(i+offset)] || b.getSample(1,i)!=-original[(size_t)(i+offset)])throw std::runtime_error("A no es passthrough");}std::array<float,hop> got{};while(p.popFFT(got)){for(float x:got){if(cursor<n){if(std::abs(x-original[(size_t)cursor])>1e-7)throw std::runtime_error("FIFO o canal L incorrecto");transform[(size_t)cursor++]=x;}}read++;}}
  if(cursor!=n)throw std::runtime_error("FIFO incompleto");juce::dsp::WindowingFunction<float> w(n,juce::dsp::WindowingFunction<float>::hann);w.multiplyWithWindowingTable(transform.data(),n);juce::dsp::FFT fft(SpectrumProcessor::order);fft.performFrequencyOnlyForwardTransform(transform.data());double val=spectrum_math::bandPeakPower(transform.data(),n,sr,freq*std::pow(2.,-1./12.),freq*std::pow(2.,1./12.));double db=10*std::log10(val);if(std::abs(db+20)>0.9)throw std::runtime_error("FFT/nivel fuera de tolerancia");p.releaseResources();checks++;
 }
 SpectrumProcessor a,b;a.setUiSetting("tilt",2);a.setUiSetting("displayGain",3.0);juce::MemoryBlock state;a.getStateInformation(state);b.setStateInformation(state.getData(),int(state.getSize()));if(int(b.getUiSetting("tilt",0))!=2 || double(b.getUiSetting("displayGain",0.0))!=3.0)throw std::runtime_error("Estado no se restaura");checks++;
 std::cout<<"OK: "<<checks<<" pruebas de procesador JUCE real (paso, FIFO, FFT y estado).\n";
}
