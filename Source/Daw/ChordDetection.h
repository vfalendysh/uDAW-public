#pragma once

#include "Session.h"

namespace studio
{
struct DetectedChord
{
    ChordEvent chord;
    float confidence = 0;
};

struct ChordAnalysis
{
    TimeRange range;
    std::vector<DetectedChord> chords;
    juce::String error;
};

ChordAnalysis detectChords(const Arrangement&, const juce::Uuid& track, TimeRange selection, int beatsPerChord,
                           const std::atomic<bool>& cancelled);
}
