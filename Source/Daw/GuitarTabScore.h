#pragma once

#include "AutoScore.h"
#include "TempoMap.h"
#include <juce_graphics/juce_graphics.h>

namespace studio::guitartab
{
// The caller supplies the lane fill and border. Times are sounding onsets
// in seconds, sorted by start, with one entry per pitch in a chord.
void paintStaff(juce::Graphics&, juce::Rectangle<int> area, TempoMap timing, double pixelsPerSecond,
                const AutoScore& score);
void paintClef(juce::Graphics&, juce::Rectangle<int> header);
}
