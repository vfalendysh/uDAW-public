#pragma once

#include "RhythmStyles.h"
#include <juce_core/juce_core.h>

struct BandDesign
{
    enum class Player { bass, piano };
    static constexpr std::array bassStyles {"Held Roots", "Pulse", "Walking"};
    static constexpr std::array pianoStyles {"Block chords", "Arpeggio", "Offbeat comping", "Ballad"};

    Player player = Player::bass;
    int style = 0, variation = RhythmStyles::main, feel = RhythmStyles::normal;
    int complexity = 50, intensity = 100, fills = RhythmStyles::noFills;
    juce::Uuid harmony {juce::Uuid::null()}, rhythm {juce::Uuid::null()};

    bool valid() const
    {
        const auto basicBass = static_cast<int>(bassStyles.size());
        const auto styleValid = player == Player::bass
            ? juce::isPositiveAndBelow(style, basicBass + RhythmStyles::count) &&
                RhythmStyles::validVariation(style - basicBass, variation)
            : player == Player::piano && juce::isPositiveAndBelow(style, static_cast<int>(pianoStyles.size()));
        return styleValid && juce::isPositiveAndBelow(complexity, 101) && juce::isPositiveAndBelow(intensity, 101) &&
            juce::isPositiveAndBelow(feel, static_cast<int>(RhythmStyles::feels.size())) &&
            juce::isPositiveAndBelow(fills, static_cast<int>(RhythmStyles::fills.size()));
    }

    bool operator==(const BandDesign&) const = default;
};
