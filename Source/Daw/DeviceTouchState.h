#pragma once

#include "Session.h"
#include "PluginHost.h"

struct Session::DeviceTouchState
{
    struct Gesture
    {
        std::shared_ptr<PluginRuntime> runtime;
        PluginLaneKey key;
        juce::String name;
        int index = -1;
        uint64_t revision = 0;
        int64_t begin = 0, last = 0;
        float base = 0;
        std::vector<std::pair<int64_t, float>> points;
    };
    std::vector<std::shared_ptr<PluginRuntime>> armed;
    std::vector<Gesture> pending;
};
