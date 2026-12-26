#pragma once

#include <array>
#include <cstddef>

namespace studio::smoozy
{
enum Control : std::size_t
{
    compOn, compSustain, compBlend, compTone, compLevel, compPickup,
    cutOn, cutGain, cutVolume, cutBass, cutTreble, cutClip,
    sunOn, sunGain, sunLevel, sunBass, sunTreble, sunTrim,
    goldOn, goldGain, goldTreble, goldOutput,
    echoOn, echoLevel, echoFeedback, echoTime, echoMode, echoTrails,
    roomOn, roomLevel, roomTone, roomTime, roomMode,
    controlCount
};

enum EchoMode { digital, analog, tape, warm, modulated, reverse, diffuse, octave, warp, glitch };
enum RoomMode { room, hall, plate, spring, modulation, dynamic, shimmer, echoRoom };

using Sound = std::array<float, controlCount>;
inline constexpr std::array<const char*, 2> pickupNames {"Single Coil", "Humbucker"};
inline constexpr std::array<const char*, 3> clipNames {"Symmetric", "Asymmetric", "High Headroom"};
inline constexpr std::array<const char*, 10> echoNames {
    "Digital", "Analog", "Tape", "Warm", "Modulated", "Reverse", "Diffused", "Shimmer", "Warp", "Glitch"
};
inline constexpr std::array<const char*, 8> roomNames {
    "Room", "Hall", "Plate", "Spring", "Modulated", "Dynamic", "Shimmer", "Echo"
};

struct ControlInfo
{
    const char* id;
    const char* caption;
    const char* units = "";
    float low = 0, high = 100, interval = 1, initial = 50, skew = 1;
};

inline constexpr std::array<ControlInfo, controlCount> controls {{
    {"comp-on", "Bypass", "", 0, 1, 1, 1},
    {"comp-sustain", "Sustain", "%", 0, 100, 1, 34},
    {"comp-blend", "Blend", "%", 0, 100, 1, 49},
    {"comp-tone", "Tone", "%", 0, 100, 1, 53},
    {"comp-level", "Level", "dB", -18, 12, .5f, 0},
    {"comp-pickup", "Pickup", "", 0, 1, 1, 0},
    {"cut-on", "Bypass", "", 0, 1, 1, 0},
    {"cut-gain", "Gain", "%", 0, 100, 1, 31},
    {"cut-volume", "Volume", "dB", -18, 12, .5f, 0},
    {"cut-bass", "Bass", "%", 0, 100, 1, 58},
    {"cut-treble", "Treble", "%", 0, 100, 1, 51},
    {"cut-clip", "Clipping", "", 0, 2, 1, 0},
    {"sun-on", "Bypass", "", 0, 1, 1, 1},
    {"sun-gain", "Gain", "%", 0, 100, 1, 30},
    {"sun-level", "Level", "dB", -18, 12, .5f, 0},
    {"sun-bass", "Bass", "%", 0, 100, 1, 52},
    {"sun-treble", "Treble", "%", 0, 100, 1, 54},
    {"sun-trim", "Saturation", "%", 0, 100, 1, 31},
    {"gold-on", "Bypass", "", 0, 1, 1, 0},
    {"gold-gain", "Gain", "%", 0, 100, 1, 28},
    {"gold-treble", "Treble", "%", 0, 100, 1, 50},
    {"gold-output", "Output", "dB", -18, 12, .5f, 0},
    {"echo-on", "Bypass", "", 0, 1, 1, 1},
    {"echo-level", "Level", "%", 0, 100, 1, 18},
    {"echo-feedback", "Feedback", "%", 0, 100, 1, 34},
    {"echo-time", "Time", "ms", 20, 2000, 1, 342, .48f},
    {"echo-mode", "Mode", "", 0, 9, 1, tape},
    {"echo-trails", "Trails", "", 0, 1, 1, 1},
    {"room-on", "Bypass", "", 0, 1, 1, 1},
    {"room-level", "Level", "%", 0, 100, 1, 16},
    {"room-tone", "Tone", "%", 0, 100, 1, 58},
    {"room-time", "Time", "s", .25f, 8, .05f, 1.7f, .60f},
    {"room-mode", "Mode", "", 0, 7, 1, plate}
}};

inline constexpr Sound defaults = [] {
    Sound values {};
    for (std::size_t i = 0; i < values.size(); ++i) values[i] = controls[i].initial;
    return values;
}();

struct Pedal
{
    const char* id;
    const char* name;
    const char* type;
    const char* description;
    Control bypass;
    Control end;
    unsigned enamel, ink, accent;
};

inline constexpr std::array<Pedal, 6> pedals {{
    {"linen", "Linen", "Parallel Compressor", "Blend in sustain while keeping the initial pick attack.",
     compOn, cutOn, 0xffc7c8b4, 0xff232923, 0xff753d33},
    {"clearcut", "Clearcut", "Open Overdrive", "Shape the bass before clipping and the treble after it.",
     cutOn, sunOn, 0xff58496c, 0xfff6ecff, 0xffd9a9ff},
    {"sunroom", "Sunroom", "Warm Overdrive", "Add a rounded, slightly asymmetrical breakup with a separate saturation trim.",
     sunOn, goldOn, 0xff986441, 0xfffff3d8, 0xffffd998},
    {"aurum", "Aurum", "Parallel Overdrive", "Raise Gain to bring the clipped path forward from the clean signal.",
     goldOn, echoOn, 0xffb89657, 0xff2d2415, 0xff664015},
    {"glassline", "Glassline", "Stereo Delay", "Choose the repeat character and allow echoes to trail through bypass.",
     echoOn, roomOn, 0xff7795a4, 0xff14252e, 0xff143e53},
    {"afterglow", "Afterglow", "Stereo Reverb", "Shape the space with selectable room, plate, spring and ambient algorithms.",
     roomOn, controlCount, 0xff665477, 0xffffeffc, 0xfff0b9d3}
}};
}
