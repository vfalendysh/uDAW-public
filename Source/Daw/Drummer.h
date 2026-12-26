#pragma once

#include "MidiPattern.h"
#include <atomic>

struct Arrangement;
struct AudioSource;
struct Track;
struct TimeSignature;

struct DrummerOptions
{
    static constexpr int maxBars = 4096, previewBars = 4;
    int firstBar = 1, bars = 8, style = 0;
    bool followMix = true, builtInKit = true, replace = false;
    int variation = RhythmStyles::main, feel = RhythmStyles::normal, complexity = 50, fills = RhythmStyles::someFills;
    juce::Uuid rhythm {juce::Uuid::null()};
    bool operator==(const DrummerOptions&) const = default;

    bool valid() const
    {
        return firstBar >= 1 && firstBar <= 18000 && bars >= 1 && bars <= maxBars &&
               RhythmStyles::validStyle(style) &&
               RhythmStyles::validVariation(style, variation) &&
               juce::isPositiveAndBelow(feel, static_cast<int>(RhythmStyles::feels.size())) &&
               juce::isPositiveAndBelow(complexity, 101) &&
               juce::isPositiveAndBelow(fills, static_cast<int>(RhythmStyles::fills.size()));
    }
};

namespace Drummer
{
struct BarEnergy
{
    std::vector<float> pulse;
    float peak = 0;
};
std::vector<BarEnergy> analyse(const Arrangement&, double rate, const DrummerOptions&, const std::atomic<bool>& cancelled);
int endBarForContent(const Arrangement&);
MidiPattern renderRegion(const DrummerRegion&);
void setRegionRhythm(DrummerRegion&, const std::vector<double>&);
std::vector<MidiClip> generate(const Arrangement&, double rate, const juce::Uuid& track,
                              const DrummerOptions&, const std::atomic<bool>& cancelled,
                              const std::vector<BarEnergy>* analysis = nullptr);
bool prepareSongPreview(Arrangement&, const juce::Uuid&, const DrummerOptions&, std::vector<MidiClip>);
juce::String prepareBacking(Arrangement&, double rate, const juce::Uuid& exclude);
std::shared_ptr<const AudioSource> renderPreview(const Arrangement&, Track, double rate, DrummerOptions,
                                                const std::atomic<bool>& cancelled);
}
