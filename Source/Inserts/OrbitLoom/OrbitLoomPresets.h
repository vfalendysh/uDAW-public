#pragma once
#include "OrbitLoom.h"
namespace studio::orbitLoom
{
using Preset = FactoryEffectPreset<OrbitLoom::controlCount>;
enum Category
{
    gentle,
    motion,
    colour
};
inline constexpr std::array groups{"Gentle Motion", "Wide Orbits", "Resonant Colour"};
inline constexpr std::array factory{Preset{"First Orbit", gentle, {.27f, 75, 850, 30, 70, 50, 0}},
                                    Preset{"Silk Current", gentle, {.09f, 40, 600, 12, 45, 35, 0}},
                                    Preset{"Slow Lantern", gentle, {.05f, 65, 1200, 20, 90, 45, 0}},
                                    Preset{"Soft Horizon", gentle, {.13f, 30, 1700, 10, 35, 30, 0}},
                                    Preset{"Twin Moons", motion, {.21f, 85, 700, 35, 100, 55, 0}},
                                    Preset{"Turning Sky", motion, {.43f, 90, 1100, 30, 85, 60, 0}},
                                    Preset{"Tidal Loop", motion, {.17f, 100, 500, 45, 100, 55, 0}},
                                    Preset{"Quick Comet", motion, {1.4f, 75, 1400, 25, 80, 50, 0}},
                                    Preset{"Amber Thread", colour, {.12f, 70, 450, 70, 65, 60, -2}},
                                    Preset{"Copper Ring", colour, {.3f, 60, 1900, 72, 90, 65, -2}},
                                    Preset{"Deep Glass", colour, {.07f, 95, 300, 65, 100, 70, -2}},
                                    Preset{"Bright Spindle", colour, {.7f, 55, 2600, 60, 75, 45, -1}},
                                    Preset{"Quiet Shuttle", gentle, {.06f, 35, 410, 17, 57, 55, 0}},
                                    Preset{"Evening Silk", gentle, {.14f, 56, 960, 22, 83, 50, 0}},
                                    Preset{"Pale Porcelain", gentle, {.04f, 45, 2300, 12, 20, 48, 0}},
                                    Preset{"Paper Lanterns", gentle, {.24f, 30, 630, 10, 58, 32, 0}},
                                    Preset{"Two Horizons", motion, {.19f, 90, 1400, 47, 92, 70, -1}},
                                    Preset{"Double Helix", motion, {.57f, 85, 720, 36, 100, 76, -1}},
                                    Preset{"Velvet Wheels", motion, {.32f, 70, 430, 46, 75, 70, -1}},
                                    Preset{"Slow Pendulum", motion, {.03f, 100, 780, 43, 90, 84, 0}},
                                    Preset{"Violet Filaments", colour, {.13f, 63, 1740, 68, 53, 79, -2}},
                                    Preset{"Frozen Silk", colour, {.02f, 52, 2850, 63, 70, 57, -1}},
                                    Preset{"Glowing Coils", colour, {.45f, 43, 740, 72, 88, 74, -2}},
                                    Preset{"Satin Pulse", colour, {.68f, 86, 425, 58, 50, 87, -1}}};
} // namespace studio::orbitLoom
