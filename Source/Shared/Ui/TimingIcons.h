#pragma once

#include "NoteIcon.h"

namespace studio::instrumentPanel
{
inline void drawFreeTimeIcon(juce::Graphics& g)
{
    g.drawEllipse(-9.f, -9.f, 18.f, 18.f, 1.6f);
    juce::Path hands;
    hands.startNewSubPath(0.f, -5.5f);
    hands.lineTo(0.f, 0.f);
    hands.lineTo(4.f, 2.5f);
    g.strokePath(hands, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

inline void drawHalfNoteIcon(juce::Graphics& g)
{
    // Match the quarter note stem, but leave the notehead open.
    g.drawEllipse(-7.f, 4.f, 8.f, 5.5f, 1.6f);
    g.drawLine(0.f, 6.f, 0.f, -10.f, 1.6f);
}

inline void drawBeatCycleIcon(juce::Graphics& g, int halfBeats)
{
    const auto stroke = juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path loop;
    loop.startNewSubPath(-9.f, -1.f);
    loop.lineTo(-9.f, -6.f);
    loop.quadraticTo(-9.f, -8.f, -7.f, -8.f);
    loop.lineTo(8.f, -8.f);
    loop.startNewSubPath(4.f, -11.f);
    loop.lineTo(8.f, -8.f);
    loop.lineTo(4.f, -5.f);
    g.strokePath(loop, stroke);

    const int measures = std::max(1, halfBeats / 8);
    const auto offset = -(measures - 1) * 2.f;
    for (int bar = 0; bar < measures; ++bar)
    {
        const auto y = 5.f + offset + 4.f * bar;
        const int beats = juce::jlimit(1, 4, halfBeats / 2 - 4 * bar);
        g.drawHorizontalLine(static_cast<int>(y), -9.f, 9.f);
        for (int beat = 0; beat < beats; ++beat)
        {
            const auto x = -9.f + beat * (18.f / beats);
            g.drawLine(x, y - 2.f, x, y + 2.f, 1.15f);
        }
        g.drawLine(9.f, y - (halfBeats == 1 ? 1.f : 2.f), 9.f, y + 2.f, 1.15f);
    }
    if (halfBeats == 1) g.fillEllipse(-1.1f, 3.9f, 2.2f, 2.2f);
}
}
