#include <juce_dsp/juce_dsp.h>
#include "../Source/SpectrumMath.h"
#include <array>
#include <cmath>
#include <iostream>
int main(){
 constexpr int order=14,n=1<<order;constexpr double sr=44100.0;juce::dsp::FFT fft(order);juce::dsp::WindowingFunction<float> window(n,juce::dsp::WindowingFunction<float>::hann);
 for(double f:{62.5,125.,250.,500.,1000.,2000.,4000.,8000.}){
  std::array<float,n*2> a{};for(int i=0;i<n;++i)a[(size_t)i]=float(.1*std::sin(2*3.141592653589793*f*i/sr));
  window.multiplyWithWindowingTable(a.data(),n);fft.performFrequencyOnlyForwardTransform(a.data());auto v=spectrum_math::bandPeakPower(a.data(),n,sr,f*std::pow(2.,-1./12.),f*std::pow(2.,1./12.));
  std::cout << f << " Hz: " << 10*std::log10(v) << " dB\n";if(std::abs(10*std::log10(v)+20)>0.9)return 1;
 }
}
