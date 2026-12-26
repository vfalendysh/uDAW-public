#pragma once

#include "PedalboardExtras.h"
#include <span>

namespace studio
{
struct PedalboardFactoryPedal
{
    PedalType type = PedalType::tuner;
    std::array<float, 8> settings {};
    int count = -1;
};

struct PedalboardFactoryPatch
{
    const char* name;
    std::array<PedalboardFactoryPedal, 5> pedals;
};

struct PedalboardFactoryStyle
{
    const char* name;
    std::span<const PedalboardFactoryPatch> patches;
};

extern const std::array<PedalboardFactoryStyle, 22> pedalboardFactoryStyles;
}
