#pragma once

#include "ControlStyle.h"

namespace studio
{
// Analysis selectors share one selection color and retain a distinct inset
// focus ring, including when the focused selector is already selected.
inline void paintAnalysisVisualizationButton(juce::Graphics& g, const juce::Button& button, juce::Colour category,
                                             bool hovered, bool down, bool focused)
{
    const auto face = button.getLocalBounds().toFloat().reduced(0.5f);
    const auto enabled = button.isEnabled();
    const auto selected = button.getToggleState();
    const auto active = isLightScheme() ? interfaceColours.active.interpolatedWith(accent, .28f) : interfaceColours.active;
    auto fill = selected ? active : panel;
    if (!enabled)
        fill = panel.interpolatedWith(background, 0.6f);
    // A disabled selection retains its outline, never its active fill.
    else if (hovered || down)
        fill = fill.brighter(down ? 0.32f : 0.16f);
    g.setGradientFill(juce::ColourGradient::vertical(fill.brighter(0.09f), face.getY(), fill.darker(0.25f), face.getBottom()));
    g.fillRoundedRectangle(face, 4);
    g.setColour(selected ? (enabled ? accent : grid.interpolatedWith(studio::text, .68f)) : grid);
    g.drawRoundedRectangle(face, 4, 1);
    if (enabled && focused)
    {
        g.setColour(studio::text);
        g.drawRoundedRectangle(face.reduced(2.0f), 2, 1.5f);
    }

    const auto centre = face.getCentre();
    g.addTransform(juce::AffineTransform::translation(centre.x - 8, centre.y - 8));
    g.setColour(!enabled ? studio::text.interpolatedWith(fill, 0.35f) :
                selected ? studio::text : studio::text.interpolatedWith(category, 0.40f));
}
}
