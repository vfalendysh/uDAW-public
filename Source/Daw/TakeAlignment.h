#pragma once

#include "Session.h"

namespace studio
{
inline juce::String alignTakeAttacks(const Clip& reference, const Clip& target, double maxShift, double strength,
                                    std::vector<WarpPoint>& points)
{
    if (!reference.validSourceBounds() || !target.validSourceBounds() || reference.loop || target.loop ||
        reference.compound || target.compound || std::min(reference.end(), target.end()) <= std::max(reference.start, target.start) ||
        !std::isfinite(maxShift) || maxShift < 0.02 || maxShift > 0.4 || !std::isfinite(strength) || strength < 0 || strength > 1)
        return "Select two overlapping takes with valid alignment settings.";
    const auto guide = Session::detectTransients(reference, 0.065, true);
    const auto attacks = Session::detectTransients(target, 0.065, true);
    const auto offset = reference.start - target.start;
    const auto duration = target.duration();
    constexpr double margin = 0.03;
    std::vector<WarpPoint> matches;
    for (const auto hit : attacks)
    {
        const auto after = std::lower_bound(guide.begin(), guide.end(), hit - offset);
        if (after == guide.end() && after == guide.begin()) break;
        auto nearest = after;
        if (after != guide.begin() && (after == guide.end() ||
            std::abs(*std::prev(after) + offset - hit) < std::abs(*after + offset - hit))) nearest = std::prev(after);
        const auto goal = *nearest + offset;
        if (std::abs(goal - hit) > maxShift || goal <= margin || goal >= duration - margin) continue;
        if (!matches.empty() && goal <= matches.back().target)
        {
            if (goal == matches.back().target && std::abs(goal - hit) < std::abs(goal - matches.back().source))
                matches.back().source = hit;
            continue;
        }
        matches.push_back({hit, goal});
    }

    const auto compatible = [](WarpPoint left, WarpPoint right) {
        const auto input = right.source - left.source;
        const auto output = right.target - left.target;
        return input >= margin && output >= margin && output >= input * 0.35 && output <= input * 3;
    };
    points.clear();
    points.push_back({0, 0});
    for (auto point : matches)
    {
        point.target = std::lerp(point.source, point.target, strength);
        if (compatible(points.back(), point) && compatible(point, {duration, duration})) points.push_back(point);
    }
    if (points.size() < 3)
    {
        points.clear();
        return "No reliable pair of attacks could be aligned.";
    }
    points.erase(points.begin());
    return {};
}
}
