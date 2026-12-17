#pragma once

#include <JuceHeader.h>

// Per-user data folder for Ultimate Reference:
//
//   <AppData>/UltimateReference/Presets/<Genre>/<Preset>.scpreset
//   <AppData>/UltimateReference/ReferenceSets/...
//
// Before the plugin was renamed from Spectrum Compare the folder was called
// "SpectrumCompare". On first use the legacy folder is renamed in place so
// existing custom presets and reference sets keep working. If the rename
// fails (e.g. a file inside is locked by another process) the legacy folder
// is used as-is so nothing appears lost.
inline juce::File getUltimateReferenceDataDir()
{
    auto base   = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
    auto fresh  = base.getChildFile ("UltimateReference");
    auto legacy = base.getChildFile ("SpectrumCompare");

    if (fresh.exists())
        return fresh;

    if (legacy.exists())
    {
        if (legacy.moveFileTo (fresh))
            return fresh;

        return legacy; // move failed: keep working with the old folder
    }

    return fresh;
}
