#pragma once

#include "TimelineControls.h"

namespace studio
{
inline void prepareWavDepthChoice(juce::ComboBox& box, const juce::String& title, int depth)
{
    box.setTitle(tr(title));
    box.setColour(juce::ComboBox::backgroundColourId, background);
    box.setColour(juce::ComboBox::textColourId, text);
    box.setColour(juce::ComboBox::outlineColourId, grid.brighter(0.15f));
    box.addItem(tr("16-bit PCM"), 16);
    box.addItem(tr("24-bit PCM"), 24);
    box.addItem(tr("32-bit float"), 32);
    box.setSelectedId(depth, juce::dontSendNotification);
}
}
