#pragma once

#include "Session.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace studio
{
struct DeviceDrag
{
    juce::Uuid editor, track{juce::Uuid::null()}, slot{juce::Uuid::null()};
    uint64_t revision = 0, stateVersion = 0;
    std::optional<juce::PluginDescription> plugin;

    juce::var encode() const;
    static std::optional<DeviceDrag> decode(const juce::var&);
};

enum class DevicePlacement { before, swap, after, append };

struct DeviceDrop
{
    juce::Uuid track, anchor{juce::Uuid::null()};
    DevicePlacement placement = DevicePlacement::append;
    bool copy = false;
};

struct DeviceDropPlan
{
    ProjectEdits edits;
    // Browser adds and live copies load a fresh instance before committing.
    std::optional<PluginSlot> load;
    int chainToLoad = -1, slotToLoad = -1;
    juce::String error;
};

DeviceDropPlan planDeviceDrop(const Arrangement&, const DeviceDrag&, const DeviceDrop&, bool captureCopy = true);
}
