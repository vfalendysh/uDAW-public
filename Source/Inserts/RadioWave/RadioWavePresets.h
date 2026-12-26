#pragma once

#include "RadioWave.h"

namespace studio::radioWave
{
using Radio = RadioWave;
using Preset = FactoryEffectPreset<Radio::controlCount>;
enum Category { stations, marginal, interference, sweeps, blend };

inline constexpr std::array groups {"Stations", "Weak Reception", "Interference", "Dial Sweeps", "Parallel Color"};

inline constexpr std::array factory {
    Preset{"Clear FM Carrier", stations, {Radio::fm, 50, 74, 9, 0, 0, 0, 0, .18f, 100, 0}},
    Preset{"Wideband Signal", stations, {Radio::fm, 71, 93, 4, 5, 0, 7, 0, .18f, 100, 0}},
    Preset{"AM Speech Band", stations, {Radio::am, 50, 50, 25, 9, 2, 6, 0, .18f, 100, 1.5f}},
    Preset{"Kitchen Radio", stations, {Radio::am, 26, 61, 39, 15, 2, 8, 0, .18f, 100, 1}},
    Preset{"Shortwave Centre", stations, {Radio::shortwave, 50, 51, 28, 11, 1, 10, 0, .18f, 100, 1.5f}},
    Preset{"Evening Relay", stations, {Radio::shortwave, 69, 70, 20, 14, 8, 21, 0, .18f, 100, 0}},
    Preset{"Edge of Stereo", marginal, {Radio::fm, 56, 68, 10, 38, 12, 12, 0, .18f, 100, 0}},
    Preset{"Pocket Radio Fade", marginal, {Radio::am, 47, 45, 37, 29, 17, 58, 0, .18f, 100, 1}},
    Preset{"Long-Distance Carrier", marginal, {Radio::shortwave, 52, 32, 26, 34, 19, 67, 0, .18f, 100, 2}},
    Preset{"Buried Half Step", marginal, {Radio::shortwave, 64, 25, 30, 41, 34, 63, 0, .18f, 100, 1.5f}},
    Preset{"Porch Antenna", marginal, {Radio::fm, 28, 45, 27, 33, 9, 54, 0, .18f, 100, 0}},
    Preset{"Bus Window", marginal, {Radio::am, 77, 58, 31, 39, 25, 46, 0, .18f, 100, 0}},
    Preset{"Between Stations", interference, {Radio::fm, 39, 76, 18, 76, 42, 21, 0, .18f, 100, -1.5f}},
    Preset{"Twin Carriers", interference, {Radio::am, 55, 45, 19, 35, 78, 23, 0, .18f, 100, 0}},
    Preset{"Crackling Aerial", interference, {Radio::am, 85, 34, 58, 55, 92, 35, 0, .18f, 100, -1}},
    Preset{"Nighttime Whistle", interference, {Radio::shortwave, 54, 48, 25, 48, 86, 44, 0, .18f, 100, 0}},
    Preset{"Muted Static", interference, {Radio::shortwave, 35, 24, 38, 66, 49, 18, 0, .18f, 100, -2}},
    Preset{"Dialled Past the Mark", interference, {Radio::am, 13, 32, 41, 54, 54, 29, 0, .18f, 100, 1}},
    Preset{"Slow FM Scan", sweeps, {Radio::fm, 50, 66, 11, 61, 26, 7, 94, .08f, 100, 0}},
    Preset{"Shortwave Round Trip", sweeps, {Radio::shortwave, 48, 53, 31, 46, 57, 30, 92, .13f, 100, 0}},
    Preset{"Wheel Across AM", sweeps, {Radio::am, 52, 57, 44, 40, 58, 15, 90, .29f, 100, .5f}},
    Preset{"Searching for Stereo", sweeps, {Radio::fm, 56, 54, 16, 39, 15, 18, 29, .46f, 100, 0}},
    Preset{"Aerial Tremble", sweeps, {Radio::shortwave, 50, 36, 32, 36, 27, 53, 17, .81f, 90, 1}},
    Preset{"Quick Dial Pass", sweeps, {Radio::am, 49, 40, 32, 48, 32, 12, 61, 1.22f, 85, 0}},
    Preset{"Parallel Console", blend, {Radio::am, 50, 55, 54, 0, 0, 0, 0, .18f, 43, 1}},
    Preset{"Quiet Tape-Style Edge", blend, {Radio::fm, 11, 62, 58, 0, 0, 0, 0, .18f, 39, .5f}},
    Preset{"Faded Underlay", blend, {Radio::shortwave, 51, 37, 31, 45, 32, 61, 0, .18f, 28, 0}},
    Preset{"Small Speaker Bite", blend, {Radio::am, 74, 14, 71, 0, 0, 0, 0, .18f, 73, .5f}},
    Preset{"Narrow FM Glow", blend, {Radio::fm, 92, 22, 49, 3, 0, 8, 0, .18f, 63, 0}},
    Preset{"Moving Bed of Hiss", blend, {Radio::fm, 39, 79, 5, 82, 18, 18, 50, .16f, 29, 0}}
};
}
