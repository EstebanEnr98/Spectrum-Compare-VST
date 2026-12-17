#include "../Source/PluginProcessor.h"
#include <cassert>
#include <cmath>
#include <iostream>
int main(){juce::ScopedJuceInitialiser_GUI init;for(int sr:{44100,48000,96000}){SpectrumProcessor p;p.prepareToPlay(sr,256);juce::MidiBuffer midi;int blocks=sr*2/256;for(int j=0;j<blocks;j++){juce::AudioBuffer<float>b(2,256);for(int i=0;i<256;i++){float v=.1f*std::sin(2*juce::MathConstants<double>::pi*1000*(j*256+i)/sr);b.setSample(0,i,v);b.setSample(1,i,v);}p.processBlock(b,midi);}float r=juce::Decibels::gainToDecibels(p.meterRms.load()),l=p.meterLufs.load();std::cout<<sr<<" Hz RMS "<<r<<" LUFS M "<<l<<"\n";assert(std::abs(r+23.0103)<.1&&std::abs(l+20)<.2);}std::cout<<"OK tres frecuencias de muestreo\n";}
