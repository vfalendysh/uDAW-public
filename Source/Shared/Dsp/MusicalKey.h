#pragma once

#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>

struct MusicalKey
{
    static constexpr std::array names {"Major", "Natural minor", "Harmonic minor", "Dorian", "Mixolydian"};
    static constexpr std::array<std::array<int, 7>, names.size()> intervals {{
        {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 8, 11},
        {0, 2, 3, 5, 7, 9, 10}, {0, 2, 4, 5, 7, 9, 10}
    }};
    int root = -1, scale = 0;

    bool valid() const { return root >= -1 && root < 12 && juce::isPositiveAndBelow(scale, static_cast<int>(names.size())); }
    bool contains(int pitch) const
    {
        const auto& pitches = intervals[static_cast<size_t>(scale)];
        return root < 0 || std::find(pitches.begin(), pitches.end(), (pitch - root + 12) % 12) != pitches.end();
    }
    int nearestMidiPitch(int pitch) const
    {
        pitch = std::clamp(pitch, 0, 127);
        if (root < 0 || !valid() || contains(pitch)) return pitch;
        for (int distance = 1; distance < 12; ++distance)
        {
            if (pitch >= distance && contains(pitch - distance)) return pitch - distance;
            if (pitch + distance <= 127 && contains(pitch + distance)) return pitch + distance;
        }
        return pitch;
    }
    bool operator==(const MusicalKey&) const = default;
};
