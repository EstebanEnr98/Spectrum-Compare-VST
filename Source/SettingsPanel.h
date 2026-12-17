#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <vector>

// Full settings view opened by the gear button.
//
// The original's settings are split across the same families, so the panel
// mirrors that: a rail on the left selects the family, and every parameter of
// that family is shown as a labelled combo box, toggle or slider.
class MeteringSettingsPanel : public juce::Component
{
public:
    explicit MeteringSettingsPanel (juce::AudioProcessorValueTreeState&);
    ~MeteringSettingsPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Number of groups / items, exposed for the offline checks.
    int getNumGroups() const noexcept { return groupNames.size(); }
    int getNumItems()  const noexcept { return (int) itemGroup.size(); }

private:
    void build();
    void selectGroup (int index);

    juce::AudioProcessorValueTreeState& apvts;

    juce::StringArray groupNames;
    std::vector<int> itemGroup;

    juce::OwnedArray<juce::TextButton> groupButtons;
    juce::OwnedArray<juce::Label>      itemLabels;
    juce::OwnedArray<juce::Component>  itemControls;

    juce::OwnedArray<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAtt;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment>   sliderAtt;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment>   buttonAtt;

    int current = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MeteringSettingsPanel)
};
