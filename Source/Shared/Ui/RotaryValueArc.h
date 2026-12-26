#pragma once

#include <juce_graphics/juce_graphics.h>

namespace studio
{
inline constexpr float rotaryArcStroke = 1.5f;
inline const juce::Colour rotaryArcTrackColour(0xff565b61);
inline const juce::Colour rotaryArcValueColour(0xffff8f22);

inline void paintRotaryValueArc(juce::Graphics& g, juce::Point<float> centre, float radius,
                                float start, float end, float position, float opacity,
                                juce::Colour track = rotaryArcTrackColour,
                                float strokeWidth = rotaryArcStroke, bool glow = true,
                                juce::Colour valueColour = rotaryArcValueColour, float origin = 0.0f)
{
    if (radius <= 0 || end <= start) return;
    const auto stroke = [&](const juce::Path& path, juce::Colour colour, float width) {
        g.setColour(colour.withMultipliedAlpha(opacity));
        g.strokePath(path, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    juce::Path fullArc;
    fullArc.addCentredArc(centre.x, centre.y, radius, radius, 0, start, end, true);
    stroke(fullArc, track, strokeWidth);
    if (position == origin) return;

    // For Pan and Balance, place the edge of the round cap at zero.
    // The offset depends on the channel dial's radius, not the pan value.
    if (origin == 0.5f && strokeWidth > 0.0f)
    {
        const auto offset = std::asin(juce::jmin(1.0f, 0.5f * strokeWidth / radius)) / (end - start);
        const auto delta = position - origin;
        origin += std::copysign(offset, delta);
        if (std::abs(delta) <= offset)
        {
            // Before a full cap fits, brighten the dot without reversing the arc.
            const auto angle = start + origin * (end - start);
            const auto dot = centre + juce::Point<float>(std::sin(angle), -std::cos(angle)) * radius;
            g.setColour(valueColour.withMultipliedAlpha(opacity * std::sqrt(std::abs(delta) / offset)));
            g.fillEllipse(juce::Rectangle<float>(strokeWidth, strokeWidth).withCentre(dot));
            return;
        }
    }

    juce::Path valueArc;
    const auto from = start + juce::jmin(origin, position) * (end - start);
    const auto to = start + juce::jmax(origin, position) * (end - start);
    valueArc.addCentredArc(centre.x, centre.y, radius, radius, 0, from, to, true);
    if (glow)
    {
        stroke(valueArc, valueColour.withAlpha(.20f), strokeWidth + 2.8f);
        stroke(valueArc, valueColour.withAlpha(.42f), strokeWidth + 1.3f);
    }
    stroke(valueArc, valueColour, strokeWidth);
}
}
