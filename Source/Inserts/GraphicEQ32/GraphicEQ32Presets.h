#pragma once

#include "GraphicEQ32.h"
#include <string_view>

namespace studio::graphicEQ32
{
inline constexpr std::array categories {"Utility", "Mix", "Voice", "Drums and Bass", "Instruments", "Sound Design"};

namespace detail
{
struct Anchor { float hz, db; };
using FactoryPreset = FactoryEffectPreset<GraphicEQ32::controlCount>;

constexpr FactoryPreset curve(const char* name, size_t group, float output, std::initializer_list<Anchor> anchors)
{
    FactoryPreset preset {name, group, {}};
    preset.values.back() = output;
    if (anchors.size() == 0) return preset;

    const auto bands = GraphicEQ32::frequencies;
    const auto indexOf = [&bands](float hz) { return std::find(bands.begin(), bands.end(), hz) - bands.begin(); };
    const auto* previous = anchors.begin();
    std::fill(preset.values.begin(), preset.values.begin() + indexOf(previous->hz), previous->db);
    for (const auto* next = previous + 1; next != anchors.end(); ++next)
    {
        const auto start = indexOf(previous->hz);
        const auto end = indexOf(next->hz);
        for (auto band = start; band < end; ++band)
            preset.values[static_cast<size_t>(band)] = std::lerp(previous->db, next->db,
                static_cast<float>(band - start) / static_cast<float>(end - start));
        previous = next;
    }
    std::fill(preset.values.begin() + indexOf(previous->hz), preset.values.begin() + GraphicEQ32::bandCount, previous->db);
    return preset;
}
}

using detail::curve;
inline constexpr std::array factory {
    curve("Flat", 0, 0, {}),
    curve("Clean Lift", 0, 6, {}),
    curve("Trim for Headroom", 0, -6, {}),
    curve("Subsonic Tidy", 0, 0, {{16,-10}, {25,-7}, {40,-2}, {63,0}}),
    curve("Quiet Room Hiss", 0, 0, {{5000,0}, {8000,-.5f}, {12500,-2}, {20000,-5}}),
    curve("Reduce Mains Hum at 50 Hz", 0, 0, {{40,0}, {50,-12}, {63,0}, {80,0}, {100,-6}, {125,0}, {160,-3}, {200,0}}),
    curve("Reduce Mains Hum at 60 Hz", 0, 0, {{50,0}, {63,-12}, {80,0}, {100,0}, {125,-6}, {160,0}, {200,-3}, {250,0}}),

    curve("Low-End Foundation", 1, -.5f, {{20,0}, {40,1.5f}, {80,2}, {160,1}, {315,0}}),
    curve("Air Above the Mix", 1, -1, {{2000,0}, {5000,.5f}, {10000,2}, {16000,2.5f}, {20000,1}}),
    curve("Warm Balance", 1, 0, {{25,0}, {100,1.5f}, {250,1.5f}, {630,0}, {4000,0}, {10000,-1}, {20000,-1.5f}}),
    curve("Open the Low Mids", 1, .5f, {{100,0}, {200,-1}, {315,-2}, {500,-1}, {800,0}}),
    curve("Soften the Top", 1, 0, {{2500,0}, {5000,-.5f}, {8000,-1.5f}, {16000,-2.5f}, {20000,-3}}),
    curve("Small Speaker Balance", 1, -1, {{25,-4}, {100,-1}, {250,0}, {800,1.5f}, {1600,2}, {4000,0}, {10000,-1}}),
    curve("Gentle Smile", 1, -1, {{16,0}, {50,1.2f}, {125,.7f}, {500,-.4f}, {1600,-.3f}, {5000,.6f}, {10000,1.3f}}),

    curve("Close-Mic Voice", 2, 0, {{25,-6}, {63,-4}, {125,-1}, {250,0}, {630,-.5f}, {2000,1.5f}, {5000,1}, {10000,0}}),
    curve("Vocal Air", 2, -.5f, {{63,-3}, {125,0}, {630,0}, {2000,.75f}, {6300,1.25f}, {12500,2.5f}, {20000,1.5f}}),
    curve("Less Nasal", 2, 0, {{315,0}, {630,-1}, {1000,-3}, {1600,-1.5f}, {2500,0}, {5000,.5f}, {10000,0}}),
    curve("Softer Sibilance", 2, 0, {{3150,0}, {5000,-1}, {6300,-3}, {8000,-2.5f}, {10000,-1}, {12500,0}}),
    curve("Spoken Word Focus", 2, 1, {{16,-8}, {63,-6}, {125,-2}, {250,-1}, {500,0}, {1600,1}, {3150,1.8f}, {6300,0}, {16000,-3}}),
    curve("Backing Vocal Pocket", 2, -1, {{40,-6}, {125,-4}, {250,-1}, {500,0}, {1600,-1}, {3150,-2}, {5000,0}, {10000,1}}),

    curve("Kick Weight", 3, -1, {{16,-3}, {40,0}, {63,3}, {100,1}, {200,-.5f}, {315,-2.5f}, {630,0}, {2500,1.2f}, {6300,0}}),
    curve("Snare Body and Snap", 3, -.5f, {{63,-3}, {125,0}, {200,2}, {315,0}, {500,-2.5f}, {1000,0}, {3150,2}, {6300,1}, {12500,0}}),
    curve("Round Bass Notes", 3, -1, {{16,-3}, {40,0}, {80,2}, {160,1.5f}, {315,0}, {630,-1}, {1250,0}, {5000,-1}, {12500,-3}}),
    curve("Bass String Detail", 3, 0, {{25,-2}, {63,1}, {160,0}, {315,-1.5f}, {630,0}, {1000,2}, {2000,1.5f}, {4000,0}, {10000,-2}}),
    curve("Cymbal Tame", 3, 0, {{2500,0}, {4000,-.8f}, {6300,-2}, {10000,-1.5f}, {16000,-.8f}}),
    curve("Drum Room Punch", 3, -1, {{25,-2}, {50,1}, {100,1.5f}, {250,-1}, {500,-2}, {1600,0}, {4000,1.4f}, {10000,1}}),

    curve("Fingerpicked Clarity", 4, 0, {{25,-6}, {63,-4}, {125,-1}, {200,0}, {400,-1.8f}, {800,0}, {2500,1}, {5000,1.5f}, {12500,0}}),
    curve("Electric Guitar Slot", 4, 0, {{25,-7}, {63,-4}, {125,-1.5f}, {250,0}, {400,-2}, {800,0}, {1600,1.5f}, {3150,.7f}, {6300,-1.5f}, {16000,-4}}),
    curve("Piano Hammer Detail", 4, 0, {{40,-2}, {160,0}, {400,-1}, {800,0}, {2000,1.3f}, {4000,1.8f}, {8000,.8f}, {16000,0}}),
    curve("Warm Keys", 4, -.5f, {{25,-3}, {63,0}, {160,1.5f}, {315,1}, {800,0}, {2000,0}, {5000,-1}, {10000,-2}, {20000,-3}}),
    curve("String Section Lift", 4, 0, {{25,-3}, {80,-1}, {160,0}, {315,-1.2f}, {630,0}, {2500,1}, {6300,1.5f}, {12500,.5f}}),
    curve("Space for Lead Synth", 4, -.5f, {{25,-4}, {63,-2}, {125,0}, {315,.5f}, {800,0}, {1600,-2}, {3150,-1}, {6300,0}, {12500,1}}),

    curve("Telephone Passband", 5, 0, {{16,-12}, {100,-10}, {200,-6}, {400,-2}, {630,1}, {1600,2}, {2500,0}, {4000,-4}, {6300,-9}, {16000,-12}}),
    curve("Behind the Wall", 5, 0, {{100,0}, {250,1}, {500,0}, {1000,-3}, {2000,-7}, {5000,-11}, {10000,-12}}),
    curve("Thin Glass", 5, -1, {{25,-10}, {125,-8}, {315,-4}, {800,-1}, {1600,0}, {3150,1.5f}, {6300,3}, {12500,2}}),
    curve("Narrow Midrange", 5, -1, {{80,-10}, {250,-7}, {500,-2}, {800,3}, {1000,4}, {1600,1}, {2500,-4}, {5000,-9}, {16000,-12}}),
    curve("Dark Parallel", 5, -1, {{25,-5}, {63,1}, {125,2.5f}, {315,1}, {630,-2}, {1600,-5}, {4000,-8}, {10000,-12}}),
    curve("Comb of Octaves", 5, 0, {{125,0}, {250,3}, {400,-3}, {500,3}, {800,-3}, {1000,3}, {1600,-3}, {2000,3}, {3150,-3}, {4000,3}, {6300,0}})
};

enum class QuickIcon { rumble, foundation, air, smile, warmth, lowMids, voice, deEss, drums, bass, guitar, piano };

struct QuickPreset
{
    size_t preset;
    const char* id;
    QuickIcon icon;
};

consteval QuickPreset shortcut(std::string_view name, const char* id, QuickIcon icon)
{
    for (size_t i = 0; i < factory.size(); ++i)
        if (factory[i].name == name) return {i, id, icon};
    throw "Quick preset must refer to a factory preset";
}

inline constexpr std::array quickPresets {
    shortcut("Subsonic Tidy", "rumble", QuickIcon::rumble),
    shortcut("Low-End Foundation", "foundation", QuickIcon::foundation),
    shortcut("Air Above the Mix", "air", QuickIcon::air),
    shortcut("Gentle Smile", "smile", QuickIcon::smile),
    shortcut("Warm Balance", "warmth", QuickIcon::warmth),
    shortcut("Open the Low Mids", "low-mids", QuickIcon::lowMids),
    shortcut("Close-Mic Voice", "voice", QuickIcon::voice),
    shortcut("Softer Sibilance", "de-ess", QuickIcon::deEss),
    shortcut("Drum Room Punch", "drums", QuickIcon::drums),
    shortcut("Round Bass Notes", "bass", QuickIcon::bass),
    shortcut("Electric Guitar Slot", "guitar", QuickIcon::guitar),
    shortcut("Piano Hammer Detail", "piano", QuickIcon::piano)
};
}
