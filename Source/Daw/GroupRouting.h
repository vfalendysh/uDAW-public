#pragma once

#include "Session.h"
#include "PluginHost.h"
#include "SidechainRouting.h"

struct GroupRouting
{
    explicit GroupRouting(const Arrangement& project, int outputChannels = 2, const std::bitset<64>* advanced = nullptr);

    std::array<int, 64> destination {}, keyDestination {};
    std::array<studio::SidechainRoute, 64> keySource {};
    std::array<bool, 64> suppliesKey {}, processedKey {}, keyProcessing {}, dryFeed {}, directDry {};
    std::array<bool, 64> audible {}, cue {}, hasSends {};
    std::array<std::array<int, BusSend::maxSlots>, 64> sendTargets {}, keySendTargets {};
    static constexpr size_t masterKeys = 64;
    std::array<std::array<studio::SidechainRoute, PluginRuntime::maxSlots>, masterKeys + 1> pluginKeys {};
    std::array<uint16_t, masterKeys + 1> unavailableKeys {};
    std::array<size_t, 64> order {};
    bool processes(size_t track) const { return audible[track] || hasSends[track] || cue[track] || keyProcessing[track]; }
};
