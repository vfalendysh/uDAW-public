#pragma once

#include "GuitarTabFingering.h"
#include <juce_core/juce_core.h>
#include <atomic>
#include <vector>

struct Arrangement;

namespace studio::guitartab
{
bool available(const Arrangement& project, int track);

// Run on an arrangement snapshot. Publish absolute MIDI quarters only on success.
juce::String collect(const Arrangement& project, int track, const std::atomic<bool>& cancel, std::vector<Note>& result,
                     bool chords = false);
}
