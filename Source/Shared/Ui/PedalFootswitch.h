#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace studio
{
inline void drawPedalFootswitch(juce::Graphics& g, juce::Rectangle<float> bounds, bool over, bool down, bool focused)
{
    const auto centre = bounds.getCentre();
    const auto size = std::min(32.0f, std::min(bounds.getWidth(), bounds.getHeight()) - 4.f);
    if (size <= 0) return;
    const auto washer = juce::Rectangle<float>(size, size).withCentre(centre);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(washer.expanded(2).translated(0, 2));
    g.setGradientFill({juce::Colour(0xffd9e0e2), washer.getTopLeft(), juce::Colour(0xff3e4449), washer.getBottomRight(), false});
    g.fillEllipse(washer);
    g.setColour(juce::Colour(0xff33383b));
    g.drawEllipse(washer.reduced(size * 0.09f), 1.0f);
    const auto button = washer.reduced(size * (down ? 0.25f : 0.19f));
    g.setGradientFill({juce::Colour(over ? 0xfff0f4f2 : 0xffc2ccd2), button.getTopLeft(),
                       juce::Colour(0xff485156), button.getBottomRight(), false});
    g.fillEllipse(button);
    if (focused)
    {
        g.setColour(juce::Colours::white.withAlpha(0.72f));
        g.drawEllipse(washer.expanded(2), 1.5f);
    }
}
}
