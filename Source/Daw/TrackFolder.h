#pragma once

#include <juce_core/juce_core.h>
#include <algorithm>
#include <optional>
#include <vector>

struct TrackFolder
{
    static constexpr size_t maximumCount = 64;
    juce::Uuid id;
    juce::String name;
    std::vector<juce::Uuid> members;
    enum class Size { standard, compact, superCompact };
    bool collapsed = false;
    Size size = Size::standard;
    std::optional<juce::Uuid> beforeTrack;
    bool operator==(const TrackFolder&) const = default;

    bool contains(const juce::Uuid& track) const
    {
        return std::find(members.begin(), members.end(), track) != members.end();
    }
};
