#pragma once

#include "OrbitTheatre.h"

namespace studio::orbitTheatre
{
using Preset = FactoryEffectPreset<OrbitTheatre::controlCount>;
enum Category { stages, focus, movements, spaces, blends };
inline constexpr std::array groups {"Open Stages", "Focused Sources", "Motion Studies", "Reflected Rooms", "Parallel Color"};

// Speed, radius, tilt, spread, distance, response, reflections, focus, mix, output.
inline constexpr std::array factory {
    Preset{"First Light", stages, {.12f, 64, 21, 70, 20, 55, 26, 58, 100, 0}},
    Preset{"Low Ceiling Cinema", stages, {.07f, 76, 11, 80, 28, 32, 33, 51, 92, 0}},
    Preset{"Open Wings", stages, {.10f, 83, 29, 92, 17, 44, 20, 57, 100, 0}},
    Preset{"Bright Balcony", stages, {.16f, 69, 32, 84, 24, 63, 35, 62, 91, .5f}},
    Preset{"Center and Horizon", stages, {.06f, 58, -8, 65, 16, 20, 19, 42, 85, 0}},
    Preset{"Slow Horizons", stages, {.035f, 92, -18, 91, 28, 42, 25, 58, 100, .8f}},
    Preset{"Nearfield Voice", focus, {.04f, 31, 8, 54, 10, 34, 15, 45, 82, 0}},
    Preset{"Satin Keys", focus, {.084f, 43, 23, 69, 14, 49, 16, 51, 85, .2f}},
    Preset{"Steady Lantern", focus, {.028f, 37, -11, 37, 9, 14, 11, 63, 89, 0}},
    Preset{"Room for Bass", focus, {.05f, 62, 10, 68, 15, 48, 20, 42, 74, 0}},
    Preset{"Muted Ensemble", focus, {.11f, 45, -24, 48, 27, 59, 23, 60, 80, .5f}},
    Preset{"Glass Guitar", focus, {.09f, 57, 27, 72, 21, 78, 28, 72, 87, 0}},
    Preset{"Gilded Turntable", movements, {.19f, 72, 23, 69, 22, 42, 20, 67, 84, 0}},
    Preset{"Overhead Wake", movements, {.15f, 81, 54, 77, 31, 86, 23, 77, 87, .8f}},
    Preset{"Ember Spiral", movements, {.24f, 73, -42, 58, 32, 92, 30, 74, 81, .5f}},
    Preset{"Double Arc", movements, {.31f, 85, 24, 100, 13, 50, 13, 79, 72, 0}},
    Preset{"Quiet Apparition", movements, {.072f, 84, 51, 77, 40, 90, 32, 73, 89, 1}},
    Preset{"Evening Loop", movements, {.22f, 61, -19, 67, 18, 23, 17, 66, 78, 0}},
    Preset{"Velvet Loft", spaces, {.064f, 55, 17, 67, 47, 31, 59, 52, 86, 1}},
    Preset{"Limestone Echo", spaces, {.103f, 79, -24, 84, 58, 29, 69, 63, 86, 1.2f}},
    Preset{"Atrium Glow", spaces, {.09f, 67, 30, 74, 62, 50, 78, 70, 89, 1.5f}},
    Preset{"Amber Side Walls", spaces, {.12f, 71, 11, 91, 36, 40, 52, 62, 89, .7f}},
    Preset{"Under the Dome", spaces, {.079f, 89, 52, 72, 72, 58, 86, 73, 92, 1.5f}},
    Preset{"Night Passage", spaces, {.147f, 64, -33, 84, 71, 70, 42, 64, 84, 1}},
    Preset{"Breathing Stereo", blends, {.095f, 54, 13, 89, 24, 62, 17, 44, 40, 0}},
    Preset{"Subtle Pulse", blends, {.23f, 47, 8, 81, 12, 81, 10, 48, 30, 0}},
    Preset{"Pale Chorus Bed", blends, {.21f, 78, -30, 75, 48, 38, 51, 52, 52, .5f}},
    Preset{"Faint Satellites", blends, {.37f, 89, 30, 94, 39, 89, 49, 86, 32, .3f}},
    Preset{"Side-Lit Drums", blends, {.08f, 81, 18, 99, 18, 73, 13, 84, 47, 0}},
    Preset{"Bloom Around the Lead", blends, {.055f, 76, 32, 82, 54, 56, 61, 64, 46, .2f}}
};
}
