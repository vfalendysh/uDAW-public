#pragma once

#include "SoundLibrary.h"

namespace studio
{
struct LibraryDestination
{
    double tempo = 120;
    MusicalKey key;
    bool operator==(const LibraryDestination&) const = default;
};

struct LibraryHandoffOptions
{
    bool matchTempo = true, matchKey = false;
    std::optional<int> overrideSemitones;
    bool operator==(const LibraryHandoffOptions&) const = default;
};

struct LibraryHandoff
{
    double durationRatio = 1;
    int semitones = 0;
    bool canMatchKey = false;
    std::optional<int> suggestedSemitones;
    bool needsRender() const noexcept { return durationRatio != 1 || semitones != 0; }
    bool operator==(const LibraryHandoff&) const = default;
};

std::optional<MusicalKey> taggedLibraryKey(const juce::String& filename);
juce::String libraryKeyName(MusicalKey);
LibraryDestination resolveLibraryDestination(TempoMap, double time);
LibraryHandoff resolveLibraryHandoff(const LibrarySound&, LibraryDestination, const LibraryHandoffOptions&);
juce::String prepareLibraryAudio(const LibrarySound&, const LibraryHandoff&, double playbackRate, int64_t budget, bool preview,
                                 std::shared_ptr<const AudioSource>&);
}
