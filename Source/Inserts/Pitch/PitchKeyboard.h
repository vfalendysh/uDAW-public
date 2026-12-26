#pragma once

#include <juce_graphics/juce_graphics.h>

namespace studio::pitchKeyboard
{
// Three octaves centred on the input octave. Notes are MIDI numbers, or -1 when silent.
void paint(juce::Graphics&, juce::Rectangle<float> bounds, int input, int target);
}
