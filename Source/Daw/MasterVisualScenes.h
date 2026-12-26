#pragma once

#include "MasterSpectrum.h"
#include <juce_graphics/juce_graphics.h>

namespace studio::masterVisuals
{
struct Frame
{
    static constexpr size_t sectors = 12, windows = 24;
    std::array<float, sectors> spectrum {};
    std::array<float, windows> envelope {};
    float energy = 0, accent = 0, balance = 0;

    bool operator==(const Frame&) const = default;
};

Frame read(const MasterSpectrum::Snapshot&, const MasterSpectrum::Trace*);
void drawRibbons(juce::Graphics&, juce::Rectangle<float>, const Frame&);
void drawPrism(juce::Graphics&, juce::Rectangle<float>, const Frame&);
}
