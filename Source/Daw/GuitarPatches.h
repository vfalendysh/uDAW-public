#pragma once

#include "Session.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "../Inserts/AmpStudio/AmpStudioPresets.h"
#include <span>

namespace studio
{
struct GuitarPatchInfo
{
    const char* name;
    const char* description;
    bool bass = false;
};

inline constexpr int guitarPatchPresetBase = 16;
inline constexpr int firstAmpStudioGuitarPatch = 16;
inline constexpr int firstBassDiPatch = firstAmpStudioGuitarPatch + legacyAmpTrackPatches;
inline constexpr int midnightTwangPatch = firstBassDiPatch + 3;
inline constexpr int firstSongGuitarPatch = midnightTwangPatch + 1;
extern const std::span<const GuitarPatchInfo> guitarPatches;

Track builtInGuitarPatch(int preset, bool audition);
bool guitarPatchAvailable(int preset, const juce::Array<juce::PluginDescription>& enabled);
Clip guitarPatchAuditionPhrase(double sampleRate);
}
