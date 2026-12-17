#include "../Source/PluginProcessor.h"
#include <cmath>
#include <iostream>
int main(int argc,char**argv){
 juce::ScopedJuceInitialiser_GUI gui;SpectrumProcessor p;p.setUiSetting("tilt",1);p.setUiSetting("displayGain",0.0);p.setUiSetting("mode",3);p.setUiSetting("channel",2);p.setUiSetting("detail",7);p.setUiSetting("hold",1);p.prepareToPlay(44100,256);std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditor());e->setVisible(true);juce::MidiBuffer midi;
 constexpr int blocks=352;for(int j=0;j<blocks;++j){juce::AudioBuffer<float> b(2,256);for(int i=0;i<256;++i){float x=float(.1*std::sin(2*juce::MathConstants<double>::pi*1000.*(i+j*256)/44100.));b.setSample(0,i,x);b.setSample(1,i,x);}p.processBlock(b,midi);if(j%8==7){juce::Thread::sleep(48);juce::Timer::callPendingTimersSynchronously();}}
 auto img=e->createComponentSnapshot(e->getLocalBounds());juce::File dest(argc>1?argv[1]:"/home/user/editor_test.png");std::unique_ptr<juce::FileOutputStream> os(dest.createOutputStream());juce::PNGImageFormat png;if(!os || !png.writeImageToStream(img,*os))return 1;os.reset();e.reset();p.releaseResources();std::cout<<"Imagen del editor real: "<<dest.getFullPathName()<<"\n";return 0;
}
