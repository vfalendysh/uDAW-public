#pragma once

#include "GlassComet.h"

namespace studio::glassComet
{
using Preset = FactoryEffectPreset<GlassComet::controlCount>;
enum Group { glass, pulse, atmosphere, close };
inline constexpr std::array groups {"Glass Trails", "Broken Rhythms", "Long Tails", "Close Echoes"};

// Time, fracture, feedback, crossing, drift, mix, output.
inline constexpr std::array factory {
    Preset{"Crystal Wake", glass, {314, 64, 49, 68, 22, 48, 0}},
    Preset{"Falling Facets", glass, {380, 90, 53, 85, 12, 59, -.6f}},
    Preset{"Porcelain Rays", glass, {266, 55, 31, 58, 8, 47, 0}},
    Preset{"Glass Hooves", glass, {326, 77, 43, 88, 5, 49, -.4f}},
    Preset{"Ribbon of Frost", glass, {290, 72, 62, 73, 39, 44, -.9f}},
    Preset{"Copper and Ice", glass, {421, 83, 32, 100, 3, 52, 0}},
    Preset{"Skitter Step", pulse, {190, 70, 45, 91, 0, 50, -.8f}},
    Preset{"Sparks in Threes", pulse, {160, 81, 38, 80, 0, 58, 0}},
    Preset{"Hinged Claps", pulse, {109, 93, 24, 62, 0, 64, -.4f}},
    Preset{"Broken Parade", pulse, {242, 99, 52, 98, 6, 56, -.9f}},
    Preset{"Twilight Relay", pulse, {348, 38, 55, 88, 0, 38, 0}},
    Preset{"Split Footfall", pulse, {172, 63, 23, 85, 9, 42, 0}},
    Preset{"Snow Above the City", atmosphere, {640, 73, 69, 75, 33, 44, -1}},
    Preset{"Icy Perihelion", atmosphere, {812, 100, 62, 90, 48, 56, -1.2f}},
    Preset{"Quiet Asteroid", atmosphere, {731, 80, 58, 56, 10, 35, 0}},
    Preset{"Midnight Crater", atmosphere, {850, 44, 71, 95, 37, 47, -1.5f}},
    Preset{"Lunar Dust", atmosphere, {513, 61, 68, 23, 68, 36, -.8f}},
    Preset{"Pale Satellites", atmosphere, {602, 92, 56, 97, 56, 48, -.5f}},
    Preset{"Pocket Mirror", close, {77, 0, 15, 18, 7, 32, 0}},
    Preset{"Soft Bokeh", close, {99, 16, 26, 40, 42, 40, -.3f}},
    Preset{"Blinking Neon", close, {66, 87, 29, 84, 31, 40, 0}},
    Preset{"Ribbon Slap", close, {120, 6, 2, 45, 18, 46, 0}},
    Preset{"Cracked Tile", close, {132, 81, 19, 20, 13, 37, 0}},
    Preset{"Borrowed Light", close, {91, 35, 12, 47, 29, 29, 0}}
};
}
