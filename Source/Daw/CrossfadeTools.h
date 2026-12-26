#pragma once

#include "Session.h"
#include "ClipEnvelope.h"

namespace studio
{
inline double crossfadeOverlap(const Clip& left, const Clip& right)
{
    if (left.track != right.track || left.lane != right.lane || left.start >= right.start || left.end() > right.end())
        return 0;
    return std::max(0.0, left.end() - right.start);
}

inline bool hasCrossfade(const Clip& left, const Clip& right)
{
    const auto overlap = crossfadeOverlap(left, right);
    return overlap > 0 && std::abs(left.fadeOut - overlap) < 1.0e-7 &&
           std::abs(right.fadeIn - overlap) < 1.0e-7 && left.fadeOutOffset == 0 && right.fadeInOffset == 0;
}

inline bool makeCrossfade(Clip& left, Clip& right)
{
    const auto overlap = crossfadeOverlap(left, right);
    if (overlap <= 0 || hasCrossfade(left, right)) return false;
    left.fadeOut = right.fadeIn = overlap;
    left.fadeOutOffset = right.fadeInOffset = 0.0;
    return true;
}

inline std::optional<std::pair<Clip, Clip>> slideCrossfade(Clip left, Clip right, double delta, TempoMap timing = {120, {}, {}})
{
    if (!hasCrossfade(left, right)) return std::nullopt;
    const auto leftMargin = std::min(right.start - left.start, 1.0 / left.source->rate);
    const auto rightMargin = std::min(right.end() - left.end(), 1.0 / right.source->rate);
    const auto follows = right.loop && right.loop->followsTempo();
    const auto lower = follows ? left.start + leftMargin - right.start : std::max(-right.in, left.start + leftMargin - right.start);
    const auto upper = std::min(right.end() - rightMargin - left.end(), left.sourceLimit() - left.out);
    if (lower > upper) return std::nullopt;
    const auto shift = std::clamp(delta, lower, upper);
    if (shift == 0) return std::nullopt;
    left.out += shift;
    if (follows)
    {
        const auto length = right.duration() - shift;
        right.in = right.sourceTime(shift, timing) - right.loop->begin;
        right.out = right.in + length;
    }
    else right.in += shift;
    right.start += shift;
    right.gainEnvelope = offsetClipEnvelope(right.gainEnvelope, shift);
    return std::pair{std::move(left), std::move(right)};
}
}
