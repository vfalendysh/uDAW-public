#pragma once

#include "MemoryMosaic.h"

namespace studio::memoryMosaic
{
using Preset = FactoryEffectPreset<MemoryMosaic::controlCount>;
enum Category { harmonics, fragments, clouds, afterglows, contrasts };
inline constexpr std::array groups {"Harmonics", "Fragments", "Stereo Clouds", "Afterglow", "Contrast"};
inline constexpr std::array factory {
    Preset{"Colored Glass", harmonics, {72, 31, 8, 121, 14, 58, 68, 48, 100, 0}},
    Preset{"Warm Broken Chords", harmonics, {88, 24, 4, 146, 13, 42, 33, 28, 63, .5f}},
    Preset{"Harmonic Reflection", harmonics, {91, 22, 7, 143, 13, 65, 66, 38, 78, 0}},
    Preset{"Fretboard Through Glass", harmonics, {81, 34, 6, 111, 17, 47, 71, 23, 71, 0}},
    Preset{"Evening Voicing", harmonics, {76, 41, 12, 134, 15, 39, 48, 55, 84, 0}},
    Preset{"Close Double", harmonics, {97, 10, 1.2f, 104, 17, 28, 87, 10, 32, 0}},
    Preset{"Copper Chips", fragments, {56, 79, 7, 61, 26, 63, 67, 29, 82, 0}},
    Preset{"Staccato Raster", fragments, {68, 63, 3, 48, 27, 22, 87, 6, 76, .5f}},
    Preset{"Cut Glass Ticks", fragments, {50, 71, 11, 43, 31, 79, 96, 25, 74, 0}},
    Preset{"Broken Brush Pattern", fragments, {71, 58, 5, 68, 21, 40, 66, 14, 62, 0}},
    Preset{"Pearl Inlay", fragments, {64, 43, 10, 76, 17, 36, 76, 35, 70, 0}},
    Preset{"Shards in Parallel", fragments, {51, 71, 13, 52, 29, 88, 74, 20, 49, 1}},
    Preset{"Ultramarine Cloud", clouds, {62, 69, 14, 155, 25, 94, 44, 58, 89, -1}},
    Preset{"Frozen Turquoise", clouds, {72, 73, 11, 147, 23, 90, 56, 60, 77, -.5f}},
    Preset{"Wide Glass Ceiling", clouds, {83, 41, 16, 150, 22, 100, 79, 37, 85, 0}},
    Preset{"Amber Haze", clouds, {66, 58, 10, 160, 20, 75, 20, 68, 70, 0}},
    Preset{"Violet Air", clouds, {56, 69, 16, 158, 28, 74, 53, 67, 87, -1.5f}},
    Preset{"Slow Lateral Echoes", clouds, {73, 41, 13, 160, 9, 95, 65, 48, 67, 0}},
    Preset{"After the Last Chord", afterglows, {78, 37, 9, 152, 15, 71, 54, 100, 85, 0}},
    Preset{"Stained-Glass Decay", afterglows, {68, 61, 15, 140, 15, 85, 45, 91, 92, 0}},
    Preset{"Lit Through Fog", afterglows, {75, 43, 12, 150, 16, 73, 23, 95, 70, .5f}},
    Preset{"Scattered Ring", afterglows, {59, 70, 12, 107, 23, 79, 79, 86, 89, -.5f}},
    Preset{"Quietly Receding", afterglows, {92, 27, 13, 159, 9, 54, 59, 93, 50, 0}},
    Preset{"Soft Pink Reflection", afterglows, {83, 39, 8, 150, 13, 74, 41, 76, 65, 0}},
    Preset{"Borrowed Colors", contrasts, {19, 55, 14, 132, 17, 68, 61, 45, 95, 0}},
    Preset{"Inverse Timbre", contrasts, {4, 23, 16, 112, 19, 61, 80, 30, 100, 0}},
    Preset{"Different Facets", contrasts, {23, 90, 13, 101, 22, 80, 67, 42, 82, 0}},
    Preset{"Dark Against Bright", contrasts, {11, 41, 10, 125, 17, 66, 27, 54, 82, 0}},
    Preset{"Opposite Corners", contrasts, {9, 81, 9, 89, 24, 88, 88, 29, 78, -.5f}},
    Preset{"Memory of Another Note", contrasts, {34, 61, 16, 151, 12, 76, 62, 65, 88, 0}}
};
}
