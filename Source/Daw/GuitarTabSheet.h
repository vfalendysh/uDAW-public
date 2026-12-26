#pragma once

#include "GuitarTabFingering.h"
#include "TempoMap.h"

namespace studio::guitartab
{
// A column is one attack. Frets are capo-relative and indexed low to high.
struct Column
{
    int beat = 0; // One-based beat marker, zero on a subdivision.
    std::array<int, 6> fret {-1, -1, -1, -1, -1, -1};
};

struct Staff
{
    int bar;
    TimeSignature meter;
    std::vector<Column> columns;
};

struct Sheet
{
    std::vector<Staff> rows;
    int placed = 0, outside = 0, conflicts = 0;
};

Sheet makeSheet(const Result& fingering, TempoMap timing, const std::atomic<bool>& cancel);
bool saveTabs(const juce::File& file, const juce::String& content);
using Strings = std::array<juce::String, 6>;
juce::String plainText(const Sheet&, const Strings& names, const juce::String& barLabel,
                       const std::atomic<bool>* cancel = nullptr);
}
