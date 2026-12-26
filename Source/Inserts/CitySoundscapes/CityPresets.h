#pragma once

#include "../../Shared/Ui/EffectPresets.h"

namespace studio::citySoundscapes
{
enum class City { tokyo, kyoto };
enum Control { mode, keys, firstLayer, secondLayer, thirdLayer, motion, space, controlCount };
enum class SignalVoice { chimes, piyo, cuckoo };
enum class TrainType { mixed, local, shinkansen };
enum class EventRate { sparse, normal, frequent };
inline constexpr int defaultEventRate = static_cast<int>(EventRate::normal);

inline float eventCadence(EventRate rate)
{
    switch (rate)
    {
        case EventRate::sparse: return .45f;
        case EventRate::frequent: return 2.2f;
        case EventRate::normal: break;
    }
    return 1.f;
}

struct Identity
{
    const char* name;
    const char* id;
    const char* description;
    const char* presetTitle;
    std::array<const char*, 3> layers;
    std::array<const char*, 4> groups;
    int pluginId;
};

inline constexpr Identity tokyo {
    "Day in Tokyo", "udaw.day-in-tokyo", "Play trains, street traffic, crowds, and crossing bells.",
    "Day in Tokyo presets", {"Rail", "Crowd", "Signals"}, {"Stations", "Street", "Keys", "Field Scenes"}, 611
};
inline constexpr Identity kyoto {
    "Spirit of Kyoto", "udaw.spirit-of-kyoto", "Play bamboo, running water, and resonant bells.",
    "Spirit of Kyoto presets", {"Bamboo", "Water", "Bells"}, {"Gardens", "Temples", "Keys", "Field Scenes"}, 612
};

inline constexpr int kyotoRecordingControlCount = controlCount + 3;
inline constexpr int kyotoControlCount = kyotoRecordingControlCount + 1;
using KyotoPreset = FactoryEffectPreset<kyotoControlCount>;
inline constexpr int tokyoRailControlCount = controlCount + 5;
inline constexpr int tokyoTrafficControlCount = tokyoRailControlCount + 1;
inline constexpr int tokyoCrosswalkControlCount = tokyoTrafficControlCount + 1;
inline constexpr int tokyoControlCount = tokyoCrosswalkControlCount + 1;
using TokyoPreset = FactoryEffectPreset<tokyoControlCount>;
inline constexpr std::array tokyoPresets {
    TokyoPreset{"First Train",       0, {0, 54, 83, 34, 49, 64, 39, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Platform Air",      0, {1,  0, 63, 58, 50, 42, 50, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Steel Underfoot",   0, {0, 18, 95,  4, 17, 82, 25, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Last Car Passing",  0, {1,  0, 93, 12, 30, 27, 63, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Crossing at Noon",  1, {1,  0, 28, 80, 74, 77, 26, 0, 0, defaultEventRate, defaultEventRate, 0, 36}},
    TokyoPreset{"Covered Arcade",   1, {1,  0,  7, 96, 18, 56, 58, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Side Street Rain",  1, {1,  0, 20, 71,  8, 23, 73, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Night Intersection",1,{0, 46, 45, 76, 63, 64, 54, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Platform Chimes",   2, {0, 86,  8, 17, 62, 44, 49, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"City Through Glass",2, {0, 68, 31, 38, 16, 33, 71, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Electric Commuter", 2, {0, 78, 49, 19, 26, 90, 24, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Blue Hour Keys",    2, {0, 92,  4,  6,  7, 16, 80, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Tunnel Brakes",     0, {1,  0, 100, 0,  0, 69, 23, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Signal Gantry",     0, {1,  0,   6, 0, 98, 86, 12, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Morning Express",   0, {1,  0,  82, 22, 66, 100, 21, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Empty Terminus",    0, {1,  0,  38,  3, 43,   8, 92, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Far Platform",      0, {1,  0,  30, 23, 34,  46, 76, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Last Signal",       0, {0, 21,  11,  0, 85,  10, 67, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Crowd Under the Bridge", 1, {1,  0, 59, 93,  9, 45, 80, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Quiet Crossing",    1, {1,  0,   8, 24, 44,  16, 38, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Midday Foot Traffic", 1, {1, 0, 22, 100, 3, 100, 5, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Neon Alley",        1, {0, 51,  12, 61, 31,  74, 58, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Shopfront Murmur",   1, {1,  0,   0, 94,  0,  30, 34, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"After the Rush",     1, {1,  0,  47, 38,  0,   5, 86, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Clean Station Keys",2, {0, 98,   0,  0,  0,  12, 16, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Railtone Lead",     2, {0, 89,  67,  0,  3,  72, 19, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Signal Duet",       2, {0, 72,   0,  0, 83,  61, 27, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"After Closing",     2, {0, 66,  14, 10, 23,   6, 94, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"First Light Lead",  2, {0, 100, 12,  0, 33,  98,  9, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Signal Harmony",    2, {0, 66,  27, 29, 65,  19, 84, 0, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Piyo Piyo Crossing", 1, {1, 0, 8, 29, 88, 41, 22, 1, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Cuckoo Crossing",   1, {1, 0, 0, 20, 93, 34, 20, 2, 0, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Track Joints",       0, {1, 0, 100, 0, 0, 46, 16, 0, 1, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Shinkansen Pass",    0, {1, 0, 100, 0, 0, 70, 19, 0, 2, defaultEventRate, defaultEventRate}},
    TokyoPreset{"Street Traffic",     1, {1, 0,  0,  0,  0, 42,  0, 0, 0, defaultEventRate, defaultEventRate, 0, 90}},
    TokyoPreset{"Crosswalk",          1, {1,  0,  0, 76, 81, 44, 19, 1, 0, defaultEventRate, defaultEventRate, 0, 80, 1}},
    TokyoPreset{"Busy Station",      0, {1, 0, 92, 62,  6, 56, 38, 0, 0, defaultEventRate, defaultEventRate, 1, 18}},
    TokyoPreset{"Under the Tracks",    3, {1, 0, 88, 26,  8, 42, 32, 0, 1, 1, 0, 0, 46, 0, 1}},
    TokyoPreset{"Evening Crossing",   3, {1, 0, 23, 64, 69, 48, 21, 1, 0, 0, 1, 0, 82, 1, 2}},
    TokyoPreset{"First Platform",     3, {1, 0, 91, 42, 21, 37, 50, 0, 1, 1, 0, 1, 31, 0, 3}},
    TokyoPreset{"Night Walk",          3, {1, 0,  9, 48,  0, 13, 51, 0, 0, 0, 0, 0, 59, 0, 4}},
    TokyoPreset{"Arcade Steps",        3, {1, 0,  0, 91,  4, 52, 28, 2, 0, 0, 0, 0, 35, 0, 5}},
    TokyoPreset{"Fast Line",           3, {1, 0,100, 11,  0, 89, 17, 0, 2, 2, 0, 0, 18, 0, 6}},
    TokyoPreset{"Rain at the Crossing",3, {1, 0, 17, 53, 59, 36, 48, 2, 0, 0, 0, 0, 65, 1, 7}},
    TokyoPreset{"Market Footfall",     3, {1, 0,  0,100,  0, 56, 13, 0, 0, 0, 0, 0, 38, 0, 8}},
    TokyoPreset{"Express and Local",   3, {1, 0, 84, 41, 22, 66, 31, 0, 0, 2, 1, 1, 43, 0, 9}},
    TokyoPreset{"Quiet Blocks",        3, {1, 0,  4, 21,  0,  4, 61, 0, 0, 0, 0, 0, 59, 0,10}},
    TokyoPreset{"Last Car Home",       3, {1, 0, 68, 34,  7, 24, 54, 0, 1, 0, 0, 0, 38, 0,11}},
    TokyoPreset{"Rush Hour",           3, {1, 0, 79, 78, 52, 75, 22, 1, 0, 2, 2, 1, 77, 1,12}},
    TokyoPreset{"City in Motion",      1, {1, 0, 45, 64, 43, 51, 26, 1, 0, defaultEventRate, defaultEventRate, 0, 69, 1}}
};

inline constexpr std::array kyotoPresets {
    KyotoPreset{"Bamboo at Dawn",      0, {0, 63, 76, 48, 38, 37, 53}},
    KyotoPreset{"Water Basin",         0, {1,  0, 29, 91,  6, 32, 45}},
    KyotoPreset{"Reeds after Rain",    0, {1,  0, 64, 79,  0, 58, 34}},
    KyotoPreset{"Wind in the Grove",   0, {1,  0, 87, 28, 12, 45, 52}},
    KyotoPreset{"Bell across the Hill",1, {1,  0, 28, 16, 91, 17, 79}},
    KyotoPreset{"Cedar Hall",          1, {0, 38, 59, 12, 75, 27, 64}},
    KyotoPreset{"Stone Steps",         1, {0, 36, 60, 24, 67, 51, 69}},
    KyotoPreset{"Evening at the Gate", 1, {1,  0, 34, 36, 82, 14, 86}},
    KyotoPreset{"Hollow Reed",         2, {0, 94, 38, 15, 12, 24, 54}},
    KyotoPreset{"Lacquer and String",  2, {0, 91, 70,  8,  4, 63, 27}},
    KyotoPreset{"Paper Lanterns",      2, {0, 78, 29, 20, 51, 35, 74}},
    KyotoPreset{"Quiet Courtyard",     2, {0, 87, 11, 18, 18, 14, 83}},
    KyotoPreset{"Bamboo Close Up",     0, {1,  0, 100,  0,  0, 50,  4}},
    KyotoPreset{"Fast Brook",          0, {1,  0,   0, 100, 0, 96, 16}},
    KyotoPreset{"Pond after Dusk",     0, {1,  0,  11, 52,  4,  4, 88}},
    KyotoPreset{"Wind through Reeds",  0, {1,  0,  92, 47,  0, 79, 41}},
    KyotoPreset{"Bamboo and Brook",    0, {1,  0,  65, 88,  0, 58, 24}},
    KyotoPreset{"Still Water",         0, {1,  0,   0, 64,  0,  6, 48}},
    KyotoPreset{"Temple Bell Alone",   1, {1,  0,   0,  0, 100, 14, 71}},
    KyotoPreset{"Hushed Cloister",     1, {1,  0,  18, 11, 49,  12, 94}},
    KyotoPreset{"Wooden Corridor",     1, {1,  0,  84,  3, 22,  71, 67}},
    KyotoPreset{"Bell at First Light", 1, {0, 28,  20, 43, 94,  37, 74}},
    KyotoPreset{"Incense Hall",        1, {0, 47,  28,  0, 66,   5, 95}},
    KyotoPreset{"Last Temple Bell",    1, {1,  0,   0, 14, 93,  48, 89}},
    KyotoPreset{"Bare Reed",           2, {0, 97,   0,  0,  0,  21, 11}},
    KyotoPreset{"Wood and Breath",     2, {0, 87,  95,  0,  0,  87, 18}},
    KyotoPreset{"Moonlit Arpeggio",    2, {0, 96,   8, 48, 28,  28, 79}},
    KyotoPreset{"Courtyard Air",       2, {0, 57,  36, 69,  2,   8, 65}},
    KyotoPreset{"Threshold Bells",     2, {0, 61,   0,  0, 96,  63, 52}},
    KyotoPreset{"Reed at Sundown",     2, {0, 91,  12, 16, 46,   9, 91}},
    KyotoPreset{"Bamboo Garden",       0, {1,  0, 83, 64, 12, 34, 24, 100, 49,  0}},
    KyotoPreset{"Water Harp",          0, {1,  0,  0, 96,  0, 14, 24, 100,  0,  0}},
    KyotoPreset{"Temple Courtyard",    1, {1,  0, 24, 33, 72, 25, 43, 100, 37, 46}},
    KyotoPreset{"Distant Voices",      1, {1,  0,  0, 14,  0, 20, 49, 100, 24, 76}},
    KyotoPreset{"Water Harp Court",    3, {1, 0, 20, 96,  8, 26, 35, 100, 23,  0, 1}},
    KyotoPreset{"Cicada Path",         3, {1, 0, 27, 35,  0, 37, 19, 100, 82, 14, 2}},
    KyotoPreset{"Rain on Stone",       3, {1, 0, 17, 71,  8, 28, 45, 100, 66,  0, 3}},
    KyotoPreset{"Temple Steps",        3, {1, 0, 44, 37, 39, 54, 53,  94, 27, 58, 4}},
    KyotoPreset{"Evening Bells",       3, {1, 0, 13, 31, 88, 18, 82,  97, 25, 14, 5}},
    KyotoPreset{"Lake Shore",          3, {1, 0,  0, 99,  0, 15, 16, 100, 32,  0, 6}},
    KyotoPreset{"Bamboo in Wind",      3, {1, 0, 68, 22,  2, 33, 34,  75, 83,  7, 7}},
    KyotoPreset{"Birds by the Water",  3, {1, 0,  6, 74, 11, 31, 29, 100, 28, 49, 8}},
    KyotoPreset{"Distant Visitors",    3, {1, 0, 22, 35, 26, 41, 51,  91, 36, 78, 9}},
    KyotoPreset{"Quiet Rain Garden",   3, {1, 0, 12, 41,  0, 18, 60, 100, 78,  0,10}},
    KyotoPreset{"Bell and Bamboo",     3, {1, 0, 83, 26, 77, 46, 36,  89, 26,  0,11}},
    KyotoPreset{"Water after Dusk",    3, {1, 0,  4, 83, 11,  8, 69, 100, 13, 19,12}},
    KyotoPreset{"Summer Courtyard",    3, {1, 0, 58, 34, 12, 49, 19,  96, 73, 43,13}},
    KyotoPreset{"Wind off the Lake",   3, {1, 0,  3, 68,  0, 26, 39, 100, 91,  0,14}},
    KyotoPreset{"Garden Opening",      3, {1, 0, 47, 54, 52, 47, 43, 100, 31, 36,15}},
    KyotoPreset{"Temple Garden Walk", 1, {1, 0, 64, 74, 32, 29, 36, 100, 52, 23}}
};
}
