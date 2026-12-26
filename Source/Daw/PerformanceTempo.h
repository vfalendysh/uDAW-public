#pragma once

#include "TempoMap.h"

struct PerformanceDownbeat
{
    int bar;
    double seconds;
};

inline juce::String fitPerformanceTempo(TempoMap original, std::span<const PerformanceDownbeat> downbeats,
                                         std::vector<TempoChange>& fitted)
{
    if (downbeats.size() < 2) return "Mark at least two downbeats.";
    if (downbeats.size() > 128) return "Use at most 128 downbeats.";
    for (size_t i = 0; i < downbeats.size(); ++i)
    {
        const auto [bar, time] = downbeats[i];
        if (bar < 1 || bar > 40000 || !std::isfinite(time) || time < 0 ||
            (i > 0 && (downbeats[i - 1].bar >= bar || downbeats[i - 1].seconds >= time)))
            return "Downbeat times and bar numbers must increase.";
    }
    constexpr double tolerance = 1.0e-6;
    const auto first = downbeats.front();
    const auto last = downbeats.back();
    const auto needsPickup = std::abs(first.seconds - original.timeAtBar(first.bar)) > tolerance;
    if (first.bar == 1 && needsPickup) return "Bar 1 starts at project time zero. Assign the first downbeat to a later bar.";
    const auto startBar = first.bar - static_cast<int>(needsPickup);

    auto map = std::vector<TempoChange>(original.changes.begin(), original.changes.end());
    const auto find = [&](int bar) {
        return std::lower_bound(map.begin(), map.end(), bar, [](const auto& change, int number) { return change.bar < number; });
    };
    const auto insert = [&](int bar) {
        const auto at = find(bar);
        if (at != map.end() && at->bar == bar) return;
        const auto section = original.atBar(bar);
        auto point = TempoChange::inherited(bar);
        point.overrides = section.overrides;
        if (section.following == 0)
            point.overrides.inheritTempo = point.overrides.inheritMeter = true;
        point.meter = section.meter;
        point.bpm = section.bpmAt(original.quarterAtBar(bar) - section.quarter);
        if (section.slope != 0) point.overrides.inheritTempo = false;
        map.insert(at, point);
    };

    const auto start = find(startBar);
    if ((start == map.end() || start->bar != startBar) && start != map.begin() && std::prev(start)->overrides.endBpm > 0)
        std::prev(start)->overrides.endBpm = original.bpmAtTime(original.timeAtBar(startBar));
    const auto fit = [&](PerformanceDownbeat begin, PerformanceDownbeat end) {
        const auto length = end.seconds - begin.seconds;
        if (length <= 0) return false;
        const auto bpm = 60.0 * (original.quarterAtBar(end.bar) - original.quarterAtBar(begin.bar)) / length;
        if (bpm < 30.0 - tolerance || bpm > 300.0 + tolerance) return false;
        insert(begin.bar);
        for (auto point = find(begin.bar); point != map.end() && point->bar < end.bar; ++point)
        {
            point->bpm = std::clamp(bpm, 30.0, 300.0);
            point->overrides.inheritTempo = false;
            point->overrides.endBpm = 0;
        }
        return true;
    };

    if (needsPickup && !fit({startBar, original.timeAtBar(startBar)}, first))
        return "The first downbeat does not fit the preceding bar at 30–300 BPM.";
    for (size_t i = 1; i < downbeats.size(); ++i)
        if (!fit(downbeats[i - 1], downbeats[i])) return "The marked bars must fit within 30–300 BPM.";
    insert(last.bar);
    if (map.size() > 128) return "The project supports up to 128 tempo and meter changes.";
    fitted = std::move(map);
    return {};
}
