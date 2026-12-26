#pragma once

#include "Session.h"
#include <atomic>

namespace studio::ReverseReverb
{
enum class Anchor { clipStart, syncPoint };

struct Settings
{
    int bars = 1;
    Anchor anchor = Anchor::clipStart;
    bool mirror = false;
    float levelDb = -9.f;
    float wet = 1.f;
};

struct Placement
{
    int64_t start, anchor, end;
};

std::optional<Placement> placement(const Clip&, TempoMap, double rate, Settings);
juce::String render(const Clip&, TempoMap, double rate, int64_t available, Settings,
                    const std::atomic<bool>& cancelled, Clip& result);
}
