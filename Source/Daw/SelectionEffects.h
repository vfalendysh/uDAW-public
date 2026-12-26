#pragma once

#include "Session.h"

struct SelectionEffects
{
    static juce::String prepareChain(std::vector<PluginSlot>&, double rate);
    static juce::String render(const Clip&, std::vector<PluginSlot>, TempoMap, double rate, int64_t budget,
                               const std::atomic<bool>& cancelled, std::shared_ptr<AudioSource>&);
};
