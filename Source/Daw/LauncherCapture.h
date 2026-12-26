#pragma once

#include "Session.h"

namespace studio
{
struct LauncherCapture
{
    struct Source
    {
        juce::Uuid id {juce::Uuid::null()};
        double start = 0, in = 0, out = 0;
        bool operator==(const Source&) const = default;
    };
    struct Run
    {
        int64_t first = 0, end = 0;
        std::array<Source, 64> tracks;
    };
    static constexpr size_t capacity = 768;
    std::array<Run, capacity> runs;
    size_t used = 0;
    uint64_t revision = 0, generation = 0;
    double rate = 0;
    bool recording = false, full = false;
};
}
