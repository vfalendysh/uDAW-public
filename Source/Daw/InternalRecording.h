#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <span>

struct Track;

namespace studio
{
const char* internalInputProblem(std::span<const Track>, const Track& destination);
int internalInputTrack(std::span<const Track>, const juce::Uuid&);

struct MixerInternalCapture
{
    std::array<std::array<float*, 2>, 64> sources {};
    int offset = 0;
};
}
