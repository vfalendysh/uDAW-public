#pragma once

#include <array>
#include <cstddef>

namespace studio::ampHeadLibrary
{
enum class Face { narrow, slim, deep, rack };

struct Model
{
    const char* name;
    std::size_t profile;
    Face face;
    int knobs;
};

// The three original choices retain their index and normalized automation range.
inline constexpr std::array models {
    Model{"Jazz Clean", 6, Face::slim, 3}, Model{"Blues Combo", 7, Face::narrow, 3},
    Model{"British Crunch", 8, Face::deep, 4}, Model{"American Clean", 0, Face::deep, 5},
    Model{"Tweed Bass", 1, Face::narrow, 4}, Model{"Class A Chime", 2, Face::slim, 2},
    Model{"80s Cascaded Lead", 3, Face::slim, 5}, Model{"Modern High Gain", 4, Face::rack, 5},
    Model{"British Stack", 5, Face::rack, 4}, Model{"Stereo Jazz", 9, Face::rack, 4},
    Model{"Small American", 10, Face::narrow, 2}, Model{"Tweed Club", 11, Face::deep, 5},
    Model{"Cascaded Lead Combo", 12, Face::narrow, 4}, Model{"Ironcrest 100", 13, Face::deep, 6},
    Model{"Needlepoint Lead", 14, Face::deep, 3}, Model{"Silverline Clean", 15, Face::slim, 6},
    Model{"Harbor Bass", 16, Face::deep, 3}, Model{"Spark Bass", 17, Face::narrow, 2},
    Model{"Foundry Bass", 18, Face::rack, 4}
};

struct Preset
{
    const char* name;
    std::size_t model;
    std::array<float, 6> controls; // Drive, Bass, Mid, Treble, Presence, Master (dB).
};

inline constexpr std::array presets {
    Preset{"Midnight Jazz", 0, {2.2f, 5.8f, 5.7f, 3.8f, 3.5f, -4.f}},
    Preset{"Clean Pedal Platform", 3, {2.1f, 4.8f, 5.3f, 5.4f, 4.8f, -5.f}},
    Preset{"Wide Clean Chords", 9, {3.0f, 5.3f, 4.4f, 5.9f, 5.5f, -5.f}},
    Preset{"Porchlight Clean", 10, {3.5f, 4.8f, 5.7f, 4.5f, 4.1f, -6.f}},
    Preset{"Silverline Sparkle", 15, {3.0f, 4.6f, 4.2f, 6.1f, 5.3f, -6.f}},
    Preset{"Soft Blues Breakup", 1, {3.7f, 4.7f, 5.4f, 5.3f, 4.4f, -7.f}},
    Preset{"British Rhythm", 2, {4.2f, 5.6f, 5.9f, 4.7f, 4.4f, -8.f}},
    Preset{"Tweed Sag", 4, {4.8f, 4.1f, 6.1f, 5.1f, 4.4f, -8.f}},
    Preset{"Glass Chime", 5, {3.8f, 6.0f, 4.4f, 4.6f, 4.7f, -7.f}},
    Preset{"Stack in the Room", 8, {4.6f, 5.0f, 5.9f, 4.4f, 4.0f, -8.f}},
    Preset{"Small Club Crunch", 11, {5.1f, 4.6f, 5.8f, 5.0f, 4.2f, -8.f}},
    Preset{"Late Night Edge", 1, {5.1f, 4.7f, 5.9f, 3.9f, 3.5f, -9.f}},
    Preset{"Cascaded Singing Lead", 6, {5.8f, 4.2f, 5.7f, 4.2f, 4.3f, -9.f}},
    Preset{"Modern Palm Mutes", 7, {5.9f, 4.0f, 5.6f, 4.8f, 4.3f, -9.f}},
    Preset{"Compact Lead", 12, {4.8f, 4.6f, 5.9f, 5.0f, 4.8f, -8.f}},
    Preset{"Ironcrest Low Strings", 13, {5.0f, 4.0f, 5.6f, 4.4f, 4.2f, -9.f}},
    Preset{"Needlepoint Attack", 14, {4.9f, 5.5f, 4.9f, 4.6f, 4.2f, -9.f}},
    Preset{"Dense Layered Guitars", 7, {4.6f, 3.6f, 5.8f, 4.2f, 3.8f, -9.f}},
    Preset{"Harbor Deep Bass", 16, {3.8f, 5.5f, 4.7f, 4.2f, 4.2f, -5.f}},
    Preset{"Spark Fingerstyle", 17, {3.1f, 6.1f, 5.3f, 4.7f, 4.3f, -4.f}},
    Preset{"Foundry Grit", 18, {4.8f, 4.8f, 5.1f, 5.1f, 4.1f, -7.f}},
    Preset{"Warm Pick Bass", 16, {4.9f, 4.7f, 5.6f, 5.2f, 4.5f, -6.f}}
};
}
