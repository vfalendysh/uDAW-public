#pragma once

#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <optional>

namespace studio::vowel
{
inline constexpr size_t formantCount = 4;
struct FormantControlRange
{
    float minimum, maximum, defaultValue;
    constexpr float normalizedDefault() const { return (defaultValue - minimum) / (maximum - minimum); }
};

inline constexpr FormantControlRange bandwidthRange {50.f, 150.f, 100.f};
inline constexpr FormantControlRange levelRange {0.f, 200.f, 100.f};
inline constexpr FormantControlRange sourceRange {0.f, 100.f, 19.f};

enum Dial
{
    vowelShape, formant, breath, clarity, unison, detune, spread, glide,
    attack, decay, sustain, release, vibrato, speed, velocity, output,
    firstBandwidth, firstLevel = firstBandwidth + formantCount, directSource = firstLevel + formantCount, count
};

inline constexpr size_t quickCount = firstBandwidth;
using QuickPatch = std::array<float, quickCount>;
using Patch = std::array<float, count>;

enum class PatchUnits { displayed, normalized };

constexpr Patch withDefaultFormantControls(const QuickPatch& quick, PatchUnits units = PatchUnits::displayed)
{
    const auto value = [units](const FormantControlRange& range) {
        return units == PatchUnits::displayed ? range.defaultValue : range.normalizedDefault();
    };
    Patch sound {};
    std::copy(quick.begin(), quick.end(), sound.begin());
    std::fill_n(sound.begin() + firstBandwidth, formantCount, value(bandwidthRange));
    std::fill_n(sound.begin() + firstLevel, formantCount, value(levelRange));
    sound[directSource] = value(sourceRange);
    return sound;
}

struct Preset
{
    const char* name;
    int group;
    Patch sound;

    constexpr Preset(const char* title, int category, const QuickPatch& values)
        : name(title), group(category), sound(withDefaultFormantControls(values)) {}
};

inline constexpr std::array vowelNames {"Ah", "Eh", "Ee", "Oh", "Oo"};
inline constexpr std::array groups {"Solo", "Ensemble", "Air"};
inline constexpr std::array<Preset, 12> catalog {{
    {"Warm syllable", 0, {0,0, 8,60,  2, 6,45,  0,  18,180,82, 240,  9,5.1f,68,-6}},
    {"Gliding alto",  0, {1,2, 6,65,  1, 0, 0,220,  28,210,86, 180, 17,5.7f,75,-6}},
    {"Narrow reed",   0, {2,1, 2,84,  1, 0, 0, 50,   7,200,74, 120, 11,6.1f,86,-5}},
    {"Low round",     0, {3,-4,4,48,  2, 5,25, 95,  36,250,88, 260,  5,4.5f,67,-6}},
    {"Ten lanterns",  1, {0,0,12,56, 10,16,93,  0, 170,550,76, 850, 10,4.3f,55,-8}},
    {"Soft chamber",  1, {1.4f,-1,14,65, 5,14,72,0, 85,250,80, 580,  7,5.2f,64,-7}},
    {"Velvet oath",   1, {3.4f,1, 7,58, 6,10,85,0, 130,400,84, 730, 13,4.7f,66,-6}},
    {"Dusk choir",    1, {4,-2,17,47, 8,17,88,  0, 430,770,68,1400,  9,3.8f,52,-7}},
    {"Quiet breath",  2, {1,0,46,52,  2, 8,48, 60, 100,400,70, 480, 12,4.4f,80,-7}},
    {"Thin light",    2, {2,4,33,72,  3,11,75,  0, 180,510,68, 810,  8,6.0f,64,-8}},
    {"Open mist",     2, {0.6f,2,58,64, 5,18,88,0, 240,680,72,1300, 11,4.9f,58,-9}},
    {"Hollow ribbon", 2, {3,-3,30,73, 3, 9,60,180,  34,350,82, 390, 16,5.3f,75,-7}},
}};

inline constexpr auto extension = ".udawvowelkeys";
inline constexpr auto folder = "Presets/Vowel Keys";

// Patch files and host state share normalized values. Factory sounds use displayed units.
inline constexpr int stateVersion = 2;
std::optional<Patch> readValues(juce::InputStream&, int version);
std::optional<Patch> readPatch(const juce::File&);
juce::String savePatch(const juce::File&, const Patch&);
}
