#pragma once

#include "../SoundscapeFieldAudio.h"

namespace studio::citySoundscapes
{
inline constexpr std::array tokyoArrangements {
    "Classic", "Under the Tracks", "Evening Crossing", "First Platform", "Night Walk",
    "Arcade Steps", "Fast Line", "Rain at the Crossing", "Market Footfall",
    "Express and Local", "Quiet Blocks", "Last Car Home", "Rush Hour"
};
inline constexpr std::array kyotoArrangements {
    "Classic", "Water Harp Court", "Cicada Path", "Rain on Stone", "Temple Steps",
    "Evening Bells", "Lake Shore", "Bamboo in Wind", "Birds by the Water",
    "Distant Visitors", "Quiet Rain Garden", "Bell and Bamboo", "Water after Dusk",
    "Summer Courtyard", "Wind off the Lake", "Garden Opening"
};

struct SceneRecipe
{
    uint32_t seed, first, stride;
    std::array<float, 5> periods, delays, pans;
};

inline constexpr std::array tokyoRecipes {
    SceneRecipe{143,  1, 3, {64, 51, 30, 71, 97}, {0,  3,  8, 18, 26}, {-.08f, .16f, -.29f, .31f, .03f}},
    SceneRecipe{259,  4, 7, {49, 64, 25, 74, 81}, {0, 20,  2, 16, 37}, { .24f,-.11f,  .22f,-.16f, .05f}},
    SceneRecipe{311,  3, 3, {66, 45, 41, 81, 90}, {0,  0, 13, 32, 17}, {-.13f, .06f,  .32f, .22f,-.12f}},
    SceneRecipe{457, 10, 9, {56, 89, 52, 76, 94}, {0, 24,  7, 20, 29}, { .04f, .13f, -.21f,-.29f, .10f}},
    SceneRecipe{523, 15, 7, {31, 49, 22, 73, 62}, {0,  6,  0,  9, 32}, {-.16f, .26f,  .01f,-.11f, .04f}},
    SceneRecipe{607,  8, 9, {46, 62, 39, 87, 59}, {0,  0, 14,  6, 27}, { .17f,-.04f, -.31f, .32f,-.10f}},
    SceneRecipe{719, 12, 3, {51, 67, 28, 53, 69}, {0, 18,  6,  1, 25}, {-.21f, .25f,  .19f,-.08f, .02f}},
    SceneRecipe{827,  6, 7, {37, 64, 19, 72, 48}, {0, 10,  0, 19, 15}, { .13f, .19f, -.24f,-.28f, .01f}},
    SceneRecipe{947,  0, 9, {55, 61, 33, 60, 88}, {0,  1, 11, 22, 31}, {-.07f, .25f,  .30f,-.18f, .04f}},
    SceneRecipe{1063, 9, 3, {79, 95, 53, 97, 87}, {0, 23,  4, 13, 17}, {-.25f,-.10f,  .33f, .29f,-.03f}},
    SceneRecipe{1201, 5, 7, {63, 75, 43, 89, 92}, {0,  2, 15, 21, 28}, { .24f,-.12f, -.14f,-.22f, .08f}},
    SceneRecipe{1289, 7, 9, {41, 58, 24, 79, 64}, {0,  0,  4, 13, 11}, {-.16f, .08f,  .25f,-.16f, .02f}}
};
inline constexpr std::array kyotoRecipes {
    SceneRecipe{149, 0, 1, {49, 63, 39, 55, 74}, {0,  4, 18,  3, 31}, {-.17f, .16f,  .30f,-.27f, .14f}},
    SceneRecipe{277, 1, 5, {57, 38, 67, 76, 55}, {0,  0, 17, 24, 29}, { .29f,-.13f, -.18f, .14f,-.23f}},
    SceneRecipe{317, 2, 1, {41, 64, 56, 84, 70}, {0,  0, 22, 11,  6}, { .08f, .06f, -.36f, .20f, .25f}},
    SceneRecipe{467, 0, 5, {68, 75, 51, 57, 59}, {0,  8,  9,  7, 14}, {-.28f, .18f,  .27f,-.18f,-.17f}},
    SceneRecipe{547, 1, 1, {61, 77, 63, 86, 60}, {0, 13,  4,  4, 20}, { .15f, .14f, -.15f, .33f,-.30f}},
    SceneRecipe{617, 1, 5, {66, 69, 57, 74, 61}, {0,  3, 22,  9, 25}, { .03f, .19f,  .26f,-.21f, .31f}},
    SceneRecipe{727, 2, 1, {58, 56, 45, 67, 79}, {0,  0, 23, 17, 32}, { .13f,-.25f, -.13f, .27f, .16f}},
    SceneRecipe{809, 0, 5, {43, 75, 61, 79, 67}, {0, 14,  3,  8, 31}, {-.18f, .31f,  .10f,-.15f,-.27f}},
    SceneRecipe{929, 1, 1, {65, 62, 74, 61, 47}, {0, 12, 21, 15,  0}, { .29f,-.20f, -.09f, .26f, .11f}},
    SceneRecipe{1021,2, 5, {69, 52, 56, 68, 88}, {0,  0, 18, 14, 19}, {-.04f, .21f,  .27f,-.33f,-.12f}},
    SceneRecipe{1133,0, 1, {46, 69, 72, 59, 73}, {0, 14,  4,  2, 32}, {-.29f, .21f,  .29f,-.03f,-.21f}},
    SceneRecipe{1249,1, 5, {59, 77, 54, 71, 75}, {0,  6, 25, 29, 14}, { .15f, .15f, -.32f, .18f,-.13f}},
    SceneRecipe{1343,0, 1, {54, 52, 42, 66, 81}, {0,  0,  4, 17, 38}, {-.04f, .31f,  .13f,-.23f, .09f}},
    SceneRecipe{1427,2, 5, {74, 64, 59, 87, 93}, {0,  0, 16, 23, 31}, { .28f,-.28f,  .20f,-.17f,-.09f}},
    SceneRecipe{1553,0, 1, {52, 64, 71, 63, 67}, {0,  2, 12,  5, 19}, {-.17f, .16f, -.24f, .19f, .14f}}
};

inline fieldRecording::Scene cityRecordingScene(City city, int choice, float railCadence = 1.f)
{
    using namespace soundscapeFieldAudio;
    using Clips = std::span<const fieldRecording::Clip>;
    std::array<Clips, 4> sources {};
    const auto recipe = static_cast<size_t>(choice - 1);
    const auto& design = city == City::tokyo ? tokyoRecipes[recipe] : kyotoRecipes[recipe];
#if !defined(UDAW_CITY_KYOTO)
    if (city == City::tokyo)
    {
        const auto rails = Clips(tokyoRail);
        const auto streets = Clips(tokyoStreet);
        const auto people = Clips(tokyoPeople);
        // Rail scenes expose trains recorded from a platform or in transit.
        // Outdoor scenes emphasize street traffic, nearby footsteps and weather.
        sources = {streets, choice == 6 ? rails.subspan(12, 6) : rails, people,
                   choice == 7 ? Clips(tokyoWeather) : Clips{}};
        if (choice == 4 || choice == 10) sources[0] = streets.subspan(8, 5);
        if (choice == 5 || choice == 8) sources[2] = people.subspan(3, 5);
    }
#endif
#if !defined(UDAW_CITY_TOKYO)
    if (city == City::kyoto)
    {
        sources = {kyotoWater, kyotoAir, kyotoBell, kyotoBirds};
        if (choice == 1 || choice == 3 || choice == 10) sources[0] = Clips(kyotoWater).first(1);
        if (choice == 6 || choice == 14) sources[0] = Clips(kyotoWater).last(1);
        if (choice == 2) sources[1] = Clips(kyotoAir).first(1);
        if (choice == 3 || choice == 10) sources[1] = Clips(kyotoAir).subspan(1, 1);
        if (choice == 7) sources[1] = Clips(kyotoAir).last(1);
    }
#endif
    fieldRecording::Scene scene {design.seed, {}};
    const auto railForeground = choice == 1 || choice == 3 || choice == 6 || choice == 9 || choice == 11 || choice == 12;
    const auto gardenAirForeground = choice == 2 || choice == 3 || choice == 7 || choice == 10 || choice == 13 || choice == 14;
    for (size_t i = 0; i < sources.size(); ++i)
    {
        const auto event = city == City::tokyo ? i == 1 : i == 2;
        const auto initialDelay = i == 1 && (city == City::tokyo ? railForeground : gardenAirForeground) ? 0.f : design.delays[i];
        const auto period = city == City::tokyo && event ? design.periods[i] / (.6 + .4 * railCadence) : design.periods[i];
        scene.layers[i] = {sources[i], period, initialDelay, design.first + static_cast<uint32_t>(i) * 3,
                           design.stride, design.pans[i], !event};
    }
    return scene;
}
}
