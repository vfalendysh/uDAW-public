#pragma once

#include "MidiPattern.h"

struct Arrangement;

struct AutoBassOptions
{
    static constexpr auto styles = BandDesign::bassStyles;
    static constexpr int basicStyles = static_cast<int>(styles.size());
    static constexpr int maxBars = 128;
    juce::Uuid harmony {juce::Uuid::null()}, groove {juce::Uuid::null()};
    int firstBar = 1, bars = 8, style = 0;
    bool warmBassSound = true, replace = false;
    bool useChords = false;
    int variation = RhythmStyles::main, feel = RhythmStyles::normal, complexity = 50;
    int intensity = 100, fills = RhythmStyles::noFills;

    BandDesign design() const
    {
        return {BandDesign::Player::bass, style, variation, feel, complexity, intensity, fills,
                useChords ? juce::Uuid::null() : harmony, groove};
    }

    bool valid() const
    {
        return (useChords || !harmony.isNull()) && firstBar >= 1 && firstBar <= 18000 &&
               bars >= 1 && bars <= maxBars && design().valid();
    }
};

std::vector<MidiClip> generateBass(const Arrangement&, const juce::Uuid& destination, const AutoBassOptions&);
std::vector<std::vector<double>> bandRhythm(const Arrangement&, const juce::Uuid&, int firstBar, int bars);
