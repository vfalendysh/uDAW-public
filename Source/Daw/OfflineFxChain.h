#pragma once

#include "PluginHost.h"

namespace studio
{
inline std::vector<PluginSlot> captureOfflineFxChain(std::vector<PluginSlot> chain)
{
    for (auto& slot : chain)
        if (slot.live)
        {
            slot.savedState = std::make_shared<const juce::MemoryBlock>(slot.live->captureState());
            slot.live.reset();
        }
    return chain;
}
}
