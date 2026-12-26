#pragma once

#include "BoardControls.h"
#include "../../Shared/Ui/EffectPresets.h"

namespace studio::smoozy
{
struct Setting
{
    Control first;
    std::array<float, 6> values;
};

constexpr Setting linen(float sustain, float blend, float tone, float level = 0, int pickup = 0)
{
    return {compOn, {1, sustain, blend, tone, level, static_cast<float>(pickup)}};
}
constexpr Setting clearcut(float gain, float volume, float bass, float treble, int clipping = 0)
{
    return {cutOn, {1, gain, volume, bass, treble, static_cast<float>(clipping)}};
}
constexpr Setting sunroom(float gain, float level, float bass, float treble, float saturation)
{
    return {sunOn, {1, gain, level, bass, treble, saturation}};
}
constexpr Setting aurum(float gain, float treble, float output = 0)
{
    return {goldOn, {1, gain, treble, output}};
}
constexpr Setting glassline(float level, float feedback, float time, EchoMode mode, bool trails = true)
{
    return {echoOn, {1, level, feedback, time, static_cast<float>(mode), trails ? 1.f : 0.f}};
}
constexpr Setting afterglow(float level, float tone, float time, RoomMode mode)
{
    return {roomOn, {1, level, tone, time, static_cast<float>(mode)}};
}

constexpr Sound board(std::initializer_list<Setting> selected)
{
    auto result = defaults;
    for (const auto& pedal : pedals) result[pedal.bypass] = 0.f;
    for (const auto& setting : selected)
        for (const auto& pedal : pedals)
            if (setting.first == pedal.bypass)
                for (auto control = static_cast<std::size_t>(pedal.bypass); control < pedal.end; ++control)
                    result[control] = setting.values[control - pedal.bypass];
    return result;
}

enum Category { clean, breakup, stacked, echoes, spaces, textures };
inline constexpr std::array groups {"Clean", "Breakup", "Stacked", "Echoes", "Spaces", "Textures"};
using Preset = FactoryEffectPreset<controlCount>;
inline constexpr std::array presets {
    Preset{"Linen & Sunlight", clean, defaults},
    Preset{"Aurum Clean Lift", clean, board({aurum(11, 61, 3)})},
    Preset{"Fingerpicked Cedar", clean, board({linen(49, 54, 41, 1), afterglow(12, 45, 1.1f, room)})},
    Preset{"Single-Coil Snap", clean, board({linen(32, 37, 76, 1), glassline(12, 9, 76, digital)})},
    Preset{"Mellow Neck Pickup", clean, board({linen(41, 63, 32, 1, 1), afterglow(13, 36, 1.3f, plate)})},
    Preset{"Clean Pick Attack", clean, board({linen(46, 22, 67), aurum(6, 57, 1.5f)})},
    Preset{"Long Fingerstyle Notes", clean, board({linen(77, 66, 45, -1, 1), afterglow(10, 47, 1.35f, room)})},
    Preset{"Straight Wire", clean, board({})},
    Preset{"Clearcut Edge", breakup, board({clearcut(35, 1.5f, 58, 61)})},
    Preset{"Sunroom at Noon", breakup, board({sunroom(38, -.5f, 62, 57, 35)})},
    Preset{"Soft Bronze", breakup, board({aurum(36, 40, 1), afterglow(14, 38, 1.05f, room)})},
    Preset{"Loose Low Strings", breakup, board({clearcut(44, .5f, 91, 45, 2)})},
    Preset{"Dry Maple", breakup, board({sunroom(43, -1, 37, 65, 54)})},
    Preset{"Offset Clip", breakup, board({clearcut(46, 1, 46, 53, 1), afterglow(9, 65, 1.45f, spring)})},
    Preset{"Polished Pick", breakup, board({linen(18, 29, 59), aurum(42, 68, 2)})},
    Preset{"Warm Open Chords", breakup, board({sunroom(31, 0, 68, 41, 53), glassline(14, 32, 220, analog)})},
    Preset{"Tight Double Drive", stacked, board({clearcut(51, -2, 24, 64), aurum(53, 56, 0)})},
    Preset{"Velvet Lead", stacked, board({linen(58, 51, 40, -.5f, 1), sunroom(47, 0, 52, 38, 68), aurum(30, 37, 1.5f)})},
    Preset{"Chord Grain", stacked, board({clearcut(40, -2, 54, 64, 2), sunroom(43, 0, 47, 63, 31)})},
    Preset{"Gold Behind the Glass", stacked, board({clearcut(56, -2.5f, 38, 63, 1), aurum(31, 53, 1), glassline(17, 33, 284, tape)})},
    Preset{"Lead After Hours", stacked, board({linen(47, 62, 45), sunroom(43, -1, 48, 59, 60), aurum(41, 46, 2), afterglow(21, 53, 2.65f, hall)})},
    Preset{"Low-String Definition", stacked, board({linen(30, 45, 63), clearcut(65, -3, 19, 59, 2), sunroom(29, -1, 36, 54, 41)})},
    Preset{"Burnished Lead", stacked, board({clearcut(57, -3, 47, 47, 1), sunroom(35, -2, 51, 42, 42), aurum(60, 49, 1)})},
    Preset{"Wide Open Crunch", stacked, board({clearcut(54, -2, 63, 68), sunroom(48, -1, 54, 54, 43), glassline(14, 20, 115, warm)})},
    Preset{"One Clean Repeat", echoes, board({glassline(34, 0, 320, digital)})},
    Preset{"Practice Amp Slap", echoes, board({sunroom(22, .5f, 56, 53, 26), glassline(27, 13, 88, analog)})},
    Preset{"Slow Tape Drift", echoes, board({glassline(41, 55, 540, tape), afterglow(13, 45, 1.6f, plate)})},
    Preset{"Warm Eighths", echoes, board({linen(36, 44, 52), glassline(36, 46, 245, warm)})},
    Preset{"Wide Chorus Repeats", echoes, board({glassline(43, 48, 450, modulated)})},
    Preset{"Clouded Repeats", echoes, board({glassline(39, 51, 615, diffuse)})},
    Preset{"Downbeat Stutters", echoes, board({clearcut(19, 1, 61, 59, 2), glassline(57, 33, 370, glitch, false)})},
    Preset{"Held Feedback", echoes, board({glassline(41, 71, 420, warp)})},
    Preset{"Small Plaster Room", spaces, board({afterglow(38, 52, .80f, room)})},
    Preset{"Bright Plate", spaces, board({afterglow(39, 80, 3.2f, plate)})},
    Preset{"Deep Back Wall", spaces, board({afterglow(44, 31, 5.5f, hall)})},
    Preset{"Short Tank", spaces, board({afterglow(49, 69, 1.1f, spring)})},
    Preset{"Wide Modulated Space", spaces, board({afterglow(53, 53, 4.75f, modulation)})},
    Preset{"Reverb Between Notes", spaces, board({afterglow(58, 57, 3.8f, dynamic)})},
    Preset{"Ceiling Echo", spaces, board({afterglow(44, 44, 2.35f, echoRoom)})},
    Preset{"Steel Stairwell", spaces, board({linen(23, 43, 72), afterglow(47, 62, 3.3f, plate)})},
    Preset{"Reversed Glass", textures, board({glassline(63, 27, 530, reverse), afterglow(22, 40, 2.75f, plate)})},
    Preset{"Octave Scatter", textures, board({glassline(54, 49, 573, octave), afterglow(37, 48, 3.4f, hall)})},
    Preset{"Harmonic Air", textures, board({linen(50, 51, 43, 1), afterglow(72, 70, 6.5f, shimmer)})},
    Preset{"Reeling Backwards", textures, board({glassline(76, 55, 1000, reverse), afterglow(47, 36, 6.0f, modulation)})},
    Preset{"Warbling Spring", textures, board({sunroom(28, -1, 61, 47, 22), glassline(33, 43, 305, modulated), afterglow(51, 78, 2.2f, spring)})},
    Preset{"Beneath the Notes", textures, board({linen(53, 48, 46), glassline(44, 62, 710, diffuse), afterglow(68, 30, 7.2f, dynamic)})},
    Preset{"Soft Feedback Bloom", textures, board({aurum(33, 44, .5f), glassline(63, 68, 510, warp), afterglow(32, 54, 2.1f, shimmer)})},
    Preset{"Shattered Chamber", textures, board({clearcut(33, 0, 47, 74, 1), glassline(64, 46, 483, glitch), afterglow(54, 62, 2.8f, echoRoom)})}
};
}
