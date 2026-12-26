#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace studio
{
struct TrackInputOption
{
    juce::String key, label;
    juce::StringArray channels;
    juce::String problem, captureFormat;
    juce::Uuid internalSource{juce::Uuid::null()};
};
using TrackInputOptions = std::vector<TrackInputOption>;
}
