#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>

struct ChordEvent
{
    static constexpr std::array roots {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    static constexpr std::array qualities {"Major", "Minor", "Dominant 7", "Major 7", "Minor 7", "Sus 2", "Sus 4", "Diminished", "Augmented", "No chord", "Half diminished 7", "Diminished 7", "Minor major 7", "Augmented major 7"};
    static constexpr std::array suffixes {"", "m", "7", "maj7", "m7", "sus2", "sus4", "dim", "aug", "", "m7b5", "dim7", "mMaj7", "augMaj7"};
    static constexpr int noChord = 9;
    static constexpr std::array<std::array<int, 4>, qualities.size()> tones {{
        {0, 4, 7, -1}, {0, 3, 7, -1}, {0, 4, 7, 10}, {0, 4, 7, 11}, {0, 3, 7, 10},
        {0, 2, 7, -1}, {0, 5, 7, -1}, {0, 3, 6, -1}, {0, 4, 8, -1},
        {-1, -1, -1, -1}, {0, 3, 6, 10}, {0, 3, 6, 9}, {0, 3, 7, 11}, {0, 4, 8, 11}
    }};
    double beat = 0;
    int root = 0;
    int quality = 0;

    bool valid() const
    {
        return std::isfinite(beat) && beat >= 0 &&
               juce::isPositiveAndBelow(root, static_cast<int>(roots.size())) &&
               juce::isPositiveAndBelow(quality, static_cast<int>(qualities.size()));
    }

    juce::String label() const
    {
        return quality == noChord ? juce::String("N.C.") : juce::String(roots[static_cast<size_t>(root)]) + suffixes[static_cast<size_t>(quality)];
    }

    bool operator==(const ChordEvent&) const = default;
};
