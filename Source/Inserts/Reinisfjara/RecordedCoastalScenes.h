#pragma once

#include "../SoundscapeFieldAudio.h"

namespace studio::iceland
{
inline constexpr std::array arrangements {
    "Classic", "Far Breakers", "Under the Falls", "Cave at Thaw", "Wind and Rain",
    "Glacial Runoff", "Ice at the Shore", "Basalt in Fog", "Between Waterfalls",
    "Coast at Night", "Storm Headland", "Distant River", "Dripping Rock", "Seaward Wind",
    "Winter Estuary", "Steam by the Coast", "Wind at the Falls", "Rain on the Cliffs",
    "Low Tide", "Behind the Cave", "Crossing the Headland"
};

struct CoastalRecipe
{
    uint32_t seed, first;
    std::array<float, 4> periods, pans;
};

inline constexpr std::array coastalRecipes {
    CoastalRecipe{139,0,{58,74,69,82},{ .19f,-.29f, .10f,-.14f}},
    CoastalRecipe{229,1,{49,57,82,71},{-.14f, .26f,-.21f, .22f}},
    CoastalRecipe{347,0,{78,62,53,56},{ .27f,-.25f, .19f,-.06f}},
    CoastalRecipe{443,1,{54,81,43,91},{-.15f, .20f,-.17f, .24f}},
    CoastalRecipe{563,2,{69,52,49,66},{ .13f,-.29f, .25f,-.32f}},
    CoastalRecipe{659,1,{48,65,59,63},{-.10f, .23f, .10f, .32f}},
    CoastalRecipe{743,0,{72,83,68,79},{ .17f,-.26f, .23f,-.14f}},
    CoastalRecipe{859,3,{64,47,70,83},{-.16f, .22f,-.14f, .19f}},
    CoastalRecipe{953,0,{49,79,67,86},{-.13f, .27f, .08f,-.25f}},
    CoastalRecipe{1051,1,{41,55,47,62},{ .27f,-.21f, .21f,-.19f}},
    CoastalRecipe{1163,2,{84,63,80,59},{-.23f, .15f, .18f, .26f}},
    CoastalRecipe{1283,0,{72,88,55,43},{ .25f,-.14f,-.25f, .13f}},
    CoastalRecipe{1373,1,{51,67,37,82},{ .21f, .13f,-.28f, .23f}},
    CoastalRecipe{1447,2,{77,63,58,77},{-.15f, .27f, .27f,-.20f}},
    CoastalRecipe{1559,3,{46,78,48,57},{ .19f,-.13f,-.18f, .29f}},
    CoastalRecipe{1669,0,{62,58,91,53},{-.27f, .20f,.09f,-.23f}},
    CoastalRecipe{1777,1,{58,74,51,68},{ .27f,-.18f,-.29f, .08f}},
    CoastalRecipe{1873,0,{53,91,71,85},{-.28f, .09f, .16f,-.16f}},
    CoastalRecipe{1979,2,{70,85,59,45},{ .18f,-.22f, .26f,-.21f}},
    CoastalRecipe{2063,3,{58,64,38,74},{-.18f, .24f, .13f,-.26f}}
};

inline fieldRecording::Scene coastalRecordingScene(int choice)
{
    using namespace soundscapeFieldAudio;
    using Clips = std::span<const fieldRecording::Clip>;
    const auto& recipe = coastalRecipes[static_cast<size_t>(choice - 1)];
    std::array sources {Clips(coastSurf), Clips(coastFalls), Clips(coastWind), Clips(coastDrops)};
    if (choice == 1 || choice == 18) sources[0] = Clips(coastSurf).first(1);
    if (choice == 5 || choice == 11) sources[1] = Clips(coastFalls).last(1);
    if (choice == 8) sources[1] = Clips(coastFalls).first(2);
    if (choice == 3 || choice == 12 || choice == 19) sources[3] = Clips(coastDrops).first(1);
    if (choice == 6 || choice == 14) sources[3] = Clips(coastDrops).last(1);
    fieldRecording::Scene scene {recipe.seed, {}};
    for (size_t i = 0; i < sources.size(); ++i)
        scene.layers[i] = {sources[i], recipe.periods[i], 0, recipe.first + static_cast<uint32_t>(i),
                           choice % 2 == 0 ? 1u : 5u, recipe.pans[i], true};
    return scene;
}
}
