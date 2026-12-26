#pragma once

#include "CrossfadeTools.h"

namespace studio
{
inline bool compNeighbors(const Clip& left, const Clip& right)
{
    return left.track == right.track && left.lane == 0 && right.lane == 0 && left.start < right.start &&
           left.end() < right.end() && (std::abs(left.end() - right.start) < 1e-7 || hasCrossfade(left, right));
}

inline std::optional<std::pair<Clip, Clip>> compTransition(Clip left, Clip right, double boundary, double fade, TempoMap timing = {120, {}, {}})
{
    if (!compNeighbors(left, right) || !std::isfinite(boundary) || !std::isfinite(fade) || fade < 0)
        return std::nullopt;
    const auto leftEnd = boundary + fade * 0.5;
    const auto rightStart = boundary - fade * 0.5;
    const auto sourceOut = left.in + (leftEnd - left.start);
    const auto follows = right.loop && right.loop->followsTempo();
    const auto sourceIn = follows ? right.sourceTime(rightStart - right.start, timing) - right.loop->begin :
        right.in + (rightStart - right.start);
    const auto leftFrame = 1.0 / left.source->rate;
    const auto rightFrame = 1.0 / right.source->rate;
    if (rightStart < left.start + leftFrame || leftEnd > right.end() - rightFrame ||
        sourceOut > left.sourceLimit() + 1e-8 || sourceIn < -1e-8)
        return std::nullopt;
    left.out = std::min(sourceOut, left.sourceLimit());
    if (follows) right.out = sourceIn + (right.end() - rightStart);
    right.gainEnvelope = offsetClipEnvelope(right.gainEnvelope, rightStart - right.start);
    right.start = rightStart;
    right.in = std::max(0.0, sourceIn);
    left.fadeOut = right.fadeIn = fade;
    left.fadeOutOffset = right.fadeInOffset = 0;
    left.normalizeFades();
    right.normalizeFades();
    return std::pair{std::move(left), std::move(right)};
}
}
