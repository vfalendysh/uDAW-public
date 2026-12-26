#pragma once

#include "RhythmStyles.h"

#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

inline constexpr std::array drumNames {"Kick", "Snare", "Closed hat", "Open hat", "Low tom", "Mid tom", "High tom", "Cymbal"};
inline constexpr std::array drumNotes {36, 38, 42, 46, 45, 47, 50, 49};

inline size_t drumRow(int key)
{
    switch (key)
    {
        case 35: case 36: return 0;
        case 38: case 40: return 1;
        case 46: return 3;
        case 41: case 43: case 45: return 4;
        case 47: case 48: return 5;
        case 50: return 6;
        case 49: case 51: case 57: return 7;
        default: return 2;
    }
}

struct DrummerRegion
{
    int style = 0, intensity = 100, complexity = 50, kit = 255, accents = 0, energy = 100;
    int pulses = 4, unit = 4, variation = 0;
    bool fill = false;
    int grooveVariation = -1;
    juce::Uuid rhythm {juce::Uuid::null()};
    std::vector<int> attacks;
    bool valid() const
    {
        return RhythmStyles::validStyle(style) && grooveVariation >= -1 &&
               grooveVariation < RhythmStyles::variationCount(style) &&
               (style < RhythmStyles::legacyCount || grooveVariation >= 0) && intensity >= 1 && intensity <= 150 &&
               juce::isPositiveAndBelow(complexity, 101) && juce::isPositiveAndBelow(kit, 256) &&
               juce::isPositiveAndBelow(accents, 1 << 12) && juce::isPositiveAndBelow(energy, 101) &&
               pulses >= 1 && pulses <= 12 && (unit == 4 || unit == 8) && variation >= 0 && variation <= 40000 &&
               (attacks.empty() || (!rhythm.isNull() && attacks.size() <= 128 && attacks.front() >= 0 &&
                attacks.back() < 3840 * pulses / unit &&
                std::adjacent_find(attacks.begin(), attacks.end(), std::greater_equal<int>{}) == attacks.end()));
    }
    bool operator==(const DrummerRegion&) const = default;
};

struct DrumStep
{
    int velocity = 0, repeats = 1, chance = 100;
    int gate = 0, shift = 0; // 0 gate retains the original short drum articulation.
    bool valid() const
    {
        return juce::isPositiveAndBelow(velocity, 128) && repeats >= 1 && repeats <= 4 &&
            chance >= 1 && chance <= 100 && gate >= 0 && gate <= 100 && shift >= -49 && shift <= 49;
    }
    bool operator==(const DrumStep&) const = default;
};

struct DrumLane
{
    enum Direction { forward, reverse, pingPong };
    int count = 0, phase = 0; // Zero count follows the shared pattern length.
    Direction direction = forward;
    bool operator==(const DrumLane&) const = default;
};

struct DrumSteps
{
    static constexpr int maximum = 128;
    static constexpr int maximumGroup = maximum * static_cast<int>(drumNotes.size());
    std::array<DrumLane, drumNotes.size()> lanes {};
    int columnAt(size_t row, int position) const;
    int columns = 16;
    double beats = 4;
    std::array<std::array<DrumStep, maximum>, drumNotes.size()> rows {};
    bool valid() const
    {
        return columns >= 1 && columns <= maximum && std::isfinite(beats) && beats >= 0.5 && beats <= 12 &&
            std::all_of(lanes.begin(), lanes.end(), [](const DrumLane& lane) {
                return lane.count >= 0 && lane.count <= maximum && lane.phase >= 0 && lane.phase < maximum &&
                       lane.direction >= DrumLane::forward && lane.direction <= DrumLane::pingPong;
            }) &&
            std::all_of(rows.begin(), rows.end(), [](const auto& row) {
                return std::all_of(row.begin(), row.end(), [](DrumStep step) { return step.valid(); });
            });
    }
    bool operator==(const DrumSteps&) const = default;
};
