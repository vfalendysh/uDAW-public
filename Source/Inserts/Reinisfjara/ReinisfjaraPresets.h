#pragma once

#include "../../Shared/Ui/EffectPresets.h"

namespace studio::iceland
{
inline constexpr const char* instrumentName = "Reinisfjara";
enum Parameter { playbackMode, weather, surf, falls, wind, ice, geyser, space, fieldScene, parameterCount };
inline constexpr std::array categories {"Coast", "Waterfalls", "Wind", "Glacier", "Geyser", "Field Scenes"};
using Preset = FactoryEffectPreset<parameterCount>;

inline constexpr std::array presets {
    // Playback, weather, surf, falls, wind, ice, geyser, space.
    Preset{"Black Sand",          0, {0, 1, 87, 29, 48, 56, 21, 47}},
    Preset{"Atlantic Breakers",   0, {1, 2, 100, 0, 26,  0,  0, 20}},
    Preset{"Basalt at Dawn",      0, {1, 0, 69,  7, 19, 13,  0, 66}},
    Preset{"White Foam",         0, {1, 1, 96, 24, 12,  0,  0, 35}},
    Preset{"Sea Stacks at Dusk",  0, {0, 1, 65,  0, 41, 72,  0, 69}},
    Preset{"Undertow",           0, {1, 2, 90,  0, 54, 16,  0, 40}},
    Preset{"Snowmelt Cascade",    1, {1, 1, 18, 88, 14, 30,  5, 51}},
    Preset{"Behind the Falls",   1, {1, 2,  6, 100, 8,  0,  0, 81}},
    Preset{"Highland Runoff",     1, {1, 1,  0, 81, 20, 22,  0, 22}},
    Preset{"Frozen Curtain",     1, {0, 0,  0, 65, 19, 99,  0, 63}},
    Preset{"Water over Stone",    1, {1, 0,  8, 82,  9,  8,  0, 28}},
    Preset{"Moonlit Spillway",    1, {0, 0,  9, 59,  0, 73, 12, 84}},
    Preset{"Wind off the Ice",    2, {1, 2, 11,  0, 100, 9,  0, 25}},
    Preset{"Quiet Whiteout",      2, {1, 1, 13,  0, 87,  0,  0, 58}},
    Preset{"Shelter in Basalt",   2, {1, 0, 30,  8, 45,  8,  0, 77}},
    Preset{"Polar Headland",      2, {1, 2, 57,  0, 95, 13,  0, 36}},
    Preset{"Whistling Crevice",   2, {0, 2,  0,  0, 91, 71,  0, 66}},
    Preset{"Snow over the Ridge", 2, {1, 0,  0, 12, 72, 31,  0, 88}},
    Preset{"Glacier Thaw",        3, {1, 0, 16, 37, 14, 100, 2, 55}},
    Preset{"Ice Cave",            3, {0, 0,  0,  0,  0, 100, 0, 90}},
    Preset{"Blue Fracture",       3, {0, 2,  9, 10, 35, 100, 0, 53}},
    Preset{"Drift Ice",           3, {1, 1, 55,  8, 20, 92,  0, 63}},
    Preset{"Frozen Pebbles",      3, {0, 1, 29,  8,  0, 84,  0, 18}},
    Preset{"Small Thaw",          3, {1, 0,  0, 47,  0, 85,  0, 28}},
    Preset{"First Eruption",      4, {1, 1,  0, 18, 12,  0, 100, 41}},
    Preset{"Steam over Snow",     4, {1, 0, 13, 12, 19,  0, 77, 70}},
    Preset{"Boiling Ground",      4, {1, 2,  0,  4,  6, 14, 100, 24}},
    Preset{"After the Geyser",    4, {0, 0, 11, 24, 12, 77, 71, 78}},
    Preset{"Frost on the Vent",   4, {0, 1,  0, 12, 18, 94, 85, 33}},
    Preset{"Warm Pools",          4, {1, 0,  0, 42,  0,  0, 65, 39}},
    Preset{"Far Breakers",        5, {1, 0, 73,  7, 32,  4,  0, 61, 1}},
    Preset{"Under the Falls",     5, {1, 1,  0,100, 15,  0,  0, 49, 2}},
    Preset{"Cave at Thaw",        5, {1, 0,  9, 19,  0, 89,  0, 72, 3}},
    Preset{"Wind and Rain",       5, {1, 1, 11,  6, 95,  0,  0, 18, 4}},
    Preset{"Glacial Runoff",      5, {1, 0,  0, 82, 16, 48,  0, 15, 5}},
    Preset{"Ice at the Shore",    5, {1, 1, 69,  8, 27, 86,  0, 52, 6}},
    Preset{"Basalt in Fog",       5, {1, 0, 43, 23, 54,  0,  0, 82, 7}},
    Preset{"Between Waterfalls",  5, {1, 1,  0, 97, 27, 16,  0, 25, 8}},
    Preset{"Coast at Night",      5, {1, 0, 61,  0, 35,  0,  0, 56, 9}},
    Preset{"Storm Headland",      5, {1, 2, 91, 18, 88,  9,  0, 24,10}},
    Preset{"Distant River",       5, {1, 0,  0, 63, 13, 16,  0, 62,11}},
    Preset{"Dripping Rock",       5, {1, 1,  0, 11, 13,100,  0, 35,12}},
    Preset{"Seaward Wind",        5, {1, 2, 46,  0, 81, 12,  0, 42,13}},
    Preset{"Winter Estuary",      5, {1, 0, 29, 77, 22, 53,  0, 38,14}},
    Preset{"Steam by the Coast",  5, {1, 1, 48,  8, 17,  6, 80, 61,15}},
    Preset{"Wind at the Falls",   5, {1, 2,  0, 83, 57,  0,  9, 31,16}},
    Preset{"Rain on the Cliffs",  5, {1, 1, 54, 24, 76, 17,  0, 45,17}},
    Preset{"Low Tide",            5, {1, 0, 88,  0, 21, 24,  0, 17,18}},
    Preset{"Behind the Cave",     5, {1, 0,  9, 32, 11, 81, 12, 85,19}},
    Preset{"Crossing the Headland",5,{1, 1, 71, 62, 49, 24, 17, 28,20}}
};
}
