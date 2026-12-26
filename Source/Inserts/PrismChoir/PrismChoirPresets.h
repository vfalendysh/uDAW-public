#pragma once

#include "PrismChoir.h"

namespace studio::prismChoir
{
using Preset = FactoryEffectPreset<PrismChoir::controlCount>;
enum Family { ensembles, chambers, color, air, scoring };
inline constexpr std::array groups {"Ensembles", "Chambers", "Vowel Colors", "Air and Motion", "Scoring Layers"};
inline constexpr std::array factory {
    Preset{"Prismatic Ensemble", ensembles, PrismChoir::defaults},
    Preset{"Joined Voices", ensembles, {48, 68, 14, 46, 12, 24, 34, 54, 100, .5f}},
    Preset{"Satin Quartet", ensembles, {42, 47, 26, 62, 17, 50, 55, 56, 100, 0}},
    Preset{"Rosewood Choir", ensembles, {35, 59, 32, 75, 13, 34, 52, 30, 100, .7f}},
    Preset{"Close Harmony", ensembles, {55, 77, 8, 24, 9, 19, 15, 72, 100, .8f}},
    Preset{"Distant Unison", ensembles, {26, 88, 10, 38, 29, 72, 67, 68, 100, 1}},

    Preset{"Glass Chapel", chambers, {66, 45, 21, 93, 19, 70, 78, 56, 85, .5f}},
    Preset{"Amber Vault", chambers, {33, 49, 33, 87, 24, 76, 90, 62, 96, .6f}},
    Preset{"Octagonal Room", chambers, {48, 66, 44, 89, 20, 37, 49, 34, 76, 0}},
    Preset{"Cloister at Dawn", chambers, {75, 72, 16, 59, 27, 84, 72, 67, 80, 1}},
    Preset{"Velvet Alcove", chambers, {15, 69, 15, 42, 7, 28, 36, 47, 86, 1}},
    Preset{"Winter Window", chambers, {86, 40, 24, 76, 16, 54, 59, 78, 88, .5f}},

    Preset{"Rounded U", color, {4, 62, 17, 53, 14, 41, 48, 61, 100, 1.2f}},
    Preset{"Open O", color, {24, 52, 32, 68, 14, 32, 38, 55, 100, .6f}},
    Preset{"Copper A", color, {50, 59, 16, 51, 18, 33, 53, 38, 100, 0}},
    Preset{"Silver E", color, {76, 62, 20, 64, 32, 42, 42, 42, 100, 0}},
    Preset{"Bright I", color, {96, 66, 25, 64, 26, 40, 51, 55, 100, .5f}},
    Preset{"Between Vowels", color, {61, 57, 30, 57, 29, 52, 64, 45, 100, .5f}},

    Preset{"Breath Through Silk", air, {79, 62, 36, 83, 69, 51, 61, 42, 91, .5f}},
    Preset{"Passing Lanterns", air, {65, 41, 70, 87, 44, 46, 43, 28, 100, .3f}},
    Preset{"Shoreline Drift", air, {29, 37, 82, 88, 46, 75, 86, 21, 90, .6f}},
    Preset{"Slow Northern Light", air, {53, 28, 62, 96, 36, 91, 88, 44, 100, .5f}},
    Preset{"Air in the Reeds", air, {89, 58, 51, 77, 82, 34, 33, 35, 78, .2f}},
    Preset{"Gleaming Edges", air, {94, 41, 41, 92, 45, 25, 64, 51, 74, .3f}},

    Preset{"Strings Under Glass", scoring, {58, 45, 20, 84, 11, 60, 71, 73, 33, 1}},
    Preset{"Behind the Piano", scoring, {39, 66, 19, 58, 12, 52, 63, 55, 38, .8f}},
    Preset{"Pale Guitar Halo", scoring, {75, 65, 24, 76, 25, 65, 69, 60, 43, .5f}},
    Preset{"Choral Bass Bed", scoring, {12, 76, 13, 32, 10, 47, 59, 79, 46, 1.2f}},
    Preset{"Under the Lead", scoring, {47, 85, 10, 58, 18, 70, 65, 70, 28, .6f}},
    Preset{"Cinematic Suspension", scoring, {56, 32, 47, 93, 30, 77, 94, 46, 62, .5f}}
};
}
