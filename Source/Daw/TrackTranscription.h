#pragma once

#include "MidiPattern.h"
#include <juce_core/juce_core.h>
#include <atomic>
#include <optional>

struct Arrangement;

namespace studio
{
struct TranscriptionSettings;

struct TrackNoteLimit
{
    size_t maximum;
    juce::String message;
};

struct MidiPhrase
{
    double start = 0; // Absolute MIDI quarter. Notes are relative to this point.
    MidiPattern pattern;
};

juce::String transcribeTrackToMidi(const Arrangement&, int track, TranscriptionSettings,
                                   std::vector<MidiPhrase>& result);
juce::String transcribeTrackToMidi(const Arrangement&, int track, TranscriptionSettings,
                                   std::vector<MidiPhrase>& result, const std::atomic<bool>& cancel,
                                   std::optional<TrackNoteLimit> limit = std::nullopt);
}
