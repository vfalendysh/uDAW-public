#pragma once

#include "AutomationFields.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include <tuple>

struct AutomationPoint
{
    double time = 0;
    float value = 0;
    bool operator==(const AutomationPoint&) const = default;
};
using Envelope = std::vector<AutomationPoint>;

struct PluginAutomation
{
    static constexpr size_t maxLanes = 16, maxPoints = 512;
    juce::String id;
    Envelope points;
    AutomationShape shape = AutomationShape::linear;
    bool enabled = true;

    struct SmoothSlice
    {
        double first = 0, last = 0, from = 0, to = 1;
        bool operator==(const SmoothSlice&) const = default;
    };
    std::vector<SmoothSlice> smoothSlices;
    const SmoothSlice* smoothSlice(double begin, double end) const
    {
        const auto found = std::lower_bound(smoothSlices.begin(), smoothSlices.end(), begin,
            [](const auto& span, double time) { return span.first < time; });
        return found != smoothSlices.end() && found->first == begin && found->last == end ? &*found : nullptr;
    }

    bool valid() const
    {
        if (id.isEmpty() || id.length() > 160 || points.empty() || points.size() > maxPoints ||
            static_cast<int>(shape) < 0 || static_cast<int>(shape) > static_cast<int>(AutomationShape::smooth)) return false;
        double previous = -1;
        for (const auto& item : points)
        {
            if (!std::isfinite(item.time) || item.time <= previous || item.time < 0 || item.time > 3600 ||
                !std::isfinite(item.value) || item.value < 0 || item.value > 1) return false;
            previous = item.time;
        }
        if (smoothSlices.size() > maxPoints) return false;
        previous = -1;
        for (const auto& span : smoothSlices)
        {
            if (!std::isfinite(span.first) || !std::isfinite(span.last) || !std::isfinite(span.from) || !std::isfinite(span.to) ||
                span.first <= previous || span.first < 0 || span.last <= span.first || span.last > 3600 ||
                span.from < 0 || span.to > 1 || span.to <= span.from) return false;
            previous = span.first;
        }
        return true;
    }

    float valueAt(double seconds) const
    {
        const auto next = std::upper_bound(points.begin(), points.end(), seconds,
            [](double time, const auto& item) { return time < item.time; });
        if (next == points.begin()) return points.front().value;
        if (next == points.end()) return points.back().value;
        const auto& start = *std::prev(next);
        const auto fraction = (seconds - start.time) / (next->time - start.time);
        if (shape == AutomationShape::smooth)
            if (const auto* span = smoothSlice(start.time, next->time))
            {
                const auto smooth = [](double value) { return value * value * (3 - 2 * value); };
                const auto low = smooth(span->from), high = smooth(span->to);
                if (high > low)
                {
                    const auto eased = (smooth(std::lerp(span->from, span->to, fraction)) - low) / (high - low);
                    return juce::jmap(static_cast<float>(eased), start.value, next->value);
                }
            }
        return juce::jmap(automationFraction(static_cast<float>(fraction), shape), start.value, next->value);
    }
    bool operator==(const PluginAutomation&) const = default;
};

inline bool validPluginAutomation(const std::vector<PluginAutomation>& lanes)
{
    if (lanes.size() > PluginAutomation::maxLanes) return false;
    for (auto lane = lanes.begin(); lane != lanes.end(); ++lane)
        if (!lane->valid() || std::any_of(lanes.begin(), lane, [&](const auto& previous) { return previous.id == lane->id; }))
            return false;
    return true;
}

struct PluginTimelineLane
{
    juce::String id, name;
    float baseline = 0;
    bool visible = true, compact = false;

    bool valid() const
    {
        return id.isNotEmpty() && id.length() <= 160 && name.isNotEmpty() && name.length() <= 160 &&
               std::isfinite(baseline) && baseline >= 0 && baseline <= 1;
    }
    bool operator==(const PluginTimelineLane&) const = default;
};

struct PluginLaneKey
{
    juce::Uuid track;
    int insert = -1; // The instrument uses -1.
    juce::String parameter;
    juce::Uuid slot{juce::Uuid::null()}; // Older index-based callers can still resolve the current slot.

    auto identity() const
    {
        return std::tuple{track, slot, slot.isNull() ? insert : -1, parameter};
    }
    bool operator==(const PluginLaneKey& other) const { return identity() == other.identity(); }
    bool operator<(const PluginLaneKey& other) const { return identity() < other.identity(); }
};
