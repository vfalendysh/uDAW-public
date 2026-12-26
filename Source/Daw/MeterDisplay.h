#pragma once

#include "MeterAppearance.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace studio
{
juce::Colour meterTint(MeterPalette, float position, juce::Colour standard);
void paintMeterEffect(juce::Graphics&, juce::Rectangle<float>, bool vertical, float level, float previous,
                      MeterAppearance);

class MeterPreview final : public juce::Component, private juce::Timer
{
public:
    void setStyle(MeterAppearance);
    void paint(juce::Graphics&) override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override { visibilityChanged(); }

private:
    void timerCallback() override;
    MeterAppearance appearance;
    MeterTrail trail;
    std::array<float, 2> peaks {0.3f, 0.12f};
};
}
