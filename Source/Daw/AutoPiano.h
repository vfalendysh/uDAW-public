#pragma once

#include "MidiPattern.h"

struct Arrangement;

struct AutoPianoOptions
{
    static constexpr auto styles = BandDesign::pianoStyles;
    static constexpr int maxBars = 128;
    int firstBar = 1, bars = 8, style = 0, intensity = 65, complexity = 45;
    bool replace = false;
    int feel = RhythmStyles::normal, fills = RhythmStyles::noFills;
    juce::Uuid rhythm {juce::Uuid::null()};

    BandDesign design() const
    {
        return {BandDesign::Player::piano, style, RhythmStyles::main, feel, complexity, intensity, fills,
                juce::Uuid::null(), rhythm};
    }

    bool valid() const
    {
        return firstBar >= 1 && firstBar <= 18000 && bars >= 1 && bars <= maxBars && design().valid();
    }
};

std::optional<MidiClip> generatePiano(const Arrangement&, const juce::Uuid&, const AutoPianoOptions&);
