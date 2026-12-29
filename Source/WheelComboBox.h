#pragma once

#include <JuceHeader.h>
#include <cmath>

// ComboBox que cambia de opcion con la rueda del raton, sin abrir el menu.
// Rueda hacia arriba = opcion anterior; hacia abajo = siguiente.
// v0.76 (rebuild): la rueda es circular/infinita entre los extremos: pasar
// de la ultima opcion a la primera (y viceversa) permite volver sobre los
// mismos pasos sin detenerse en los bordes.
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

        const int numItems = getNumItems();
        const int cur  = juce::jlimit (0, numItems - 1, getSelectedItemIndex());
        const int step = d < 0.0f ? 1 : -1;
        const int next = (cur + step + numItems) % numItems;
        if (next != getSelectedItemIndex())
            setSelectedItemIndex (next, juce::sendNotificationSync);
    }
};
