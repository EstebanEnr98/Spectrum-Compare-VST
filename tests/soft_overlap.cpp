#include <juce_dsp/juce_dsp.h>
#include "../Source/SpectrumMath.h"
#include <array>
#include <cmath>
#include <iostream>
int main(){constexpr int n=16384;constexpr double sr=44100;juce::dsp::FFT fft(14);juce::dsp::WindowingFunction<float>w(n,juce::dsp::WindowingFunction<float>::hann);int tests=0;
 for(double f:{125.,250.,500.,1000.,2000.,4000.,8000.}){std::array<float,n*2>a{};for(int i=0;i<n;++i)a[(size_t)i]=float(.1*std::sin(2*juce::MathConstants<double>::pi*f*i/sr));w.multiplyWithWindowingTable(a.data(),n);fft.performFrequencyOnlyForwardTransform(a.data());double c=spectrum_math::bandPeakPowerSoft(a.data(),n,sr,f);double l=spectrum_math::bandPeakPowerSoft(a.data(),n,sr,f*std::pow(2.,-1./6.));double r=spectrum_math::bandPeakPowerSoft(a.data(),n,sr,f*std::pow(2.,1./6.));double db=10*std::log10(c);double dl=10*std::log10(l/c),dr=10*std::log10(r/c);if(std::abs(db+20)>2 || dl< -23 || dl> -12 || dr< -23 || dr> -12){std::cerr<<f<<" fallo: "<<db<<' '<<dl<<' '<<dr<<'\n';return 1;}std::cout<<f<<" Hz central "<<db<<" dB; vecinas "<<dl<<" y "<<dr<<" dB relativas\n";tests++;}std::cout<<"OK "<<tests<<" pruebas JUCE\n";}
