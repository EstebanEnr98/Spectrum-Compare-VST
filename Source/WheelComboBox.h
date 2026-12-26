#pragma once

#include <JuceHeader.h>
#include <cmath>

// ComboBox que cambia de opcion con la rueda del raton, sin abrir el menu.
// Rueda hacia arriba = opcion anterior; hacia abajo = siguiente.
class WheelComboBox : public juce::ComboBox
{
public:
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const float d = std::abs (w.deltaY) >= std::abs (w.deltaX) ? w.deltaY : w.deltaX;
        if (! isEnabled() || getNumItems() <= 0 || d == 0.0f)
        {
            juce::ComboBox::mouseWheelMove (e, w);
            return;
        }

        const int cur  = juce::jmax (0, getSelectedItemIndex());
        const int next = juce::jlimit (0, getNumItems() - 1, cur + (d < 0.0f ? 1 : -1));
        if (next != getSelectedItemIndex())
            setSelectedItemIndex (next, juce::sendNotificationSync);
    }
};
