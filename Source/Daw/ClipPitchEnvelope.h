#pragma once

#include <cstddef>
#include <span>
#include <vector>
#include <juce_core/juce_core.h>

struct Clip;

namespace studio
{
struct ClipPitchPoint
{
    double position = 0;
    float semitones = 0;
    bool operator==(const ClipPitchPoint&) const = default;
};

using ClipPitchEnvelope = std::vector<ClipPitchPoint>;
inline constexpr size_t maxClipPitchPoints = 128;
inline constexpr float maxClipPitchShift = 24;

struct ClipProcessStep;

bool validClipPitchEnvelope(std::span<const ClipPitchPoint>);
bool changesClipPitch(std::span<const ClipPitchPoint>);
float clipPitchAt(std::span<const ClipPitchPoint>, double position);
ClipPitchEnvelope visibleClipPitchEnvelope(const Clip&);
juce::String updateClipPitchEnvelope(Clip&, ClipPitchEnvelope, int64_t budget);
juce::String renderClipPitchGroup(Clip&, std::span<const ClipProcessStep>, int64_t budget);
bool hasClipPitchSuffix(const Clip&);
juce::String stretchClipPitchEnvelope(Clip&, double duration, int64_t budget);
}
