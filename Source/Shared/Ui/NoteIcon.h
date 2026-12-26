#pragma once

#include <juce_graphics/juce_graphics.h>

namespace studio::instrumentPanel
{
inline void drawNoteIcon(juce::Graphics& g, int flags, bool dotted = false, bool triplet = false)
{
    const float stem = dotted || triplet ? -3.f : 0.f;
    g.fillEllipse(stem - 7, 4, 8, 5.5f);
    g.drawLine(stem, 6, stem, -10, 1.6f);
    for (int i = 0; i < flags; ++i)
    {
        const float y = -10.f + i * 4.5f;
        juce::Path flag;
        flag.startNewSubPath(stem, y);
        flag.quadraticTo(stem + 8, y + 3, stem + 6, y + 8);
        g.strokePath(flag, juce::PathStrokeType(1.6f));
    }
    if (dotted) g.fillEllipse(5, 4, 3.3f, 3.3f);
    if (triplet)
    {
        juce::Path bracket;
        bracket.startNewSubPath(2.f, 10.f);
        bracket.lineTo(2.f, 7.f);
        bracket.lineTo(12.f, 7.f);
        bracket.lineTo(12.f, 10.f);
        g.strokePath(bracket, juce::PathStrokeType(1.2f));
        for (const auto x : {2.f, 6.f, 10.f})
            g.fillEllipse(x, 3.f, 2.f, 2.f);
    }
}
}
