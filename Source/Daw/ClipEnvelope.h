#pragma once

#include "Session.h"

namespace studio
{
inline float clipGainAt(const Envelope& points, double time)
{
    if (points.empty()) return 1;
    const auto next = std::upper_bound(points.begin(), points.end(), time,
        [](double at, const AutomationPoint& point) { return at < point.time; });
    if (next == points.begin()) return next->value;
    if (next == points.end()) return points.back().value;
    const auto& before = *std::prev(next);
    return juce::jmap(static_cast<float>((time - before.time) / (next->time - before.time)), before.value, next->value);
}

inline Envelope offsetClipEnvelope(const Envelope& points, double shift)
{
    if (points.empty() || shift == 0) return points;
    Envelope result;
    result.reserve(points.size());
    if (shift > 0) result.push_back({0, clipGainAt(points, shift)});
    for (auto point : points)
        if (point.time > shift)
        {
            point.time -= shift;
            if (point.time <= Session::maxTime) result.push_back(point);
        }
    return result;
}
}
