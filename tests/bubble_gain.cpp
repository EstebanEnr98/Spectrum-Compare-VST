#include "../Source/PluginProcessor.h"
#include <cassert>
#include <cmath>
#include <iostream>
int main(){
 juce::ScopedJuceInitialiser_GUI init;SpectrumProcessor p;p.prepareToPlay(44100,256);std::unique_ptr<juce::AudioProcessorEditor> e(p.createEditor());e->setVisible(true);juce::Slider* gain=nullptr;juce::ComboBox* songs=nullptr;for(auto*c:e->getChildren()){if(auto*s=dynamic_cast<juce::Slider*>(c))gain=s;if(auto*b=dynamic_cast<juce::ComboBox*>(c);b&&b->getItemText(0)=="Sin preset")songs=b;}assert(gain&&songs);
 juce::MidiBuffer midi;for(int j=0;j<240;++j){juce::AudioBuffer<float>b(2,256);for(int i=0;i<256;++i){float v=.1f*std::sin(2*juce::MathConstants<double>::pi*1000*(j*256+i)/44100.);b.setSample(0,i,v);b.setSample(1,i,v);}auto original=b.getSample(0,10);p.processBlock(b,midi);assert(b.getSample(0,10)==original);if(j%8==7)juce::Timer::callPendingTimersSynchronously();}
 auto before=e->createComponentSnapshot(e->getLocalBounds());gain->setValue(10,juce::sendNotificationSync);auto after=e->createComponentSnapshot(e->getLocalBounds());for(int y=65;y<480;++y)for(int x=55;x<1015;++x)assert(before.getPixelAt(x,y)==after.getPixelAt(x,y));
 assert(double(p.getUiSetting("bubbleGain",0.0))==10);songs->setSelectedId(2,juce::sendNotificationSync);auto a=e->createComponentSnapshot(e->getLocalBounds());gain->setValue(0,juce::sendNotificationSync);auto b=e->createComponentSnapshot(e->getLocalBounds());int changed=0;for(int y=65;y<480;++y)for(int x=55;x<1015;++x)if(a.getPixelAt(x,y)!=b.getPixelAt(x,y))++changed;assert(changed>100);
 auto out=std::unique_ptr<juce::FileOutputStream>(juce::File("/home/user/burbujas_024.png").createOutputStream());juce::PNGImageFormat fmt;assert(out&&fmt.writeImageToStream(b,*out));out.reset();gain->setValue(5,juce::sendNotificationSync);e.reset();e.reset(p.createEditor());for(auto*c:e->getChildren())if(auto*s=dynamic_cast<juce::Slider*>(c))gain=s;assert(gain&&gain->getValue()==5);std::cout<<"OK barras intactas, burbujas movidas, audio passthrough y persistencia\n";
}
