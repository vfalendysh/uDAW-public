#pragma once

#include "Session.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace studio
{
struct LibrarySound
{
    enum class Kind { audio, midi };
    Kind kind = Kind::audio;
    juce::String name, pack, key;
    juce::File file;
    int preset = -1, bpm = 0;
    std::optional<MusicalKey> taggedKey;
    bool builtIn() const { return preset >= 0; }
    juce::String identity() const
    {
        return builtIn() ? juce::String(static_cast<int>(kind)) + ":" + juce::String(preset)
                         : file.getFullPathName();
    }
};

struct LibraryPreferences
{
    juce::StringArray folders, favourites;
    static LibraryPreferences read(const juce::File&);
    bool write(const juce::File&) const;
};

enum class TrackPatchType { audio, midi, synth, sampler, drums, mixAndFx };

struct TrackPatchEntry
{
    juce::String name, group, description;
    juce::File file;
    TrackPatchType type = TrackPatchType::audio;
    int preset = -1;
    bool builtIn() const { return preset >= 0; }
    bool supports(bool midi) const { return type == TrackPatchType::mixAndFx || midi == (type != TrackPatchType::audio); }
    juce::String identity() const { return builtIn() ? "2:" + juce::String(preset) : file.getFullPathName(); }
};

inline constexpr std::array trackPatchTypes {"Audio", "MIDI instrument", "Synth", "Sampler", "Drum kit", "Mix & FX"};
std::vector<TrackPatchEntry> scanTrackPatches(const juce::File& folder, const juce::File& previous = {},
                                            const juce::Array<juce::PluginDescription>* enabled = nullptr);
bool trackPatchPluginsAvailable(const Track&, const juce::Array<juce::PluginDescription>& enabled);
Track buildFactoryTrackPatch(int preset);

std::vector<LibrarySound> scanLoopLibrary(const juce::StringArray& folders);
MidiPattern makeDrumLoop(int style, int bars, TimeSignature meter);
}
