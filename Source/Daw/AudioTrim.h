#pragma once

#include "Session.h"
#include "ClipEnvelope.h"

namespace studio
{
inline Clip slipAudio(Clip clip, double amount)
{
    const auto shift = std::clamp(amount, -clip.in, std::max(0.0, clip.sourceLimit() - clip.out));
    clip.in += shift;
    clip.out += shift;
    return clip;
}

inline std::optional<TimeRange> rollAudioBounds(const Clip& left, const Clip& right)
{
    if (left.track != right.track || left.lane != right.lane || std::abs(left.end() - right.start) > 1.0e-7)
        return std::nullopt;
    const auto leftMinimum = std::min(left.duration(), 1.0 / left.source->rate);
    const auto rightMinimum = std::min(right.duration(), 1.0 / right.source->rate);
    const auto follows = right.loop && right.loop->followsTempo();
    const auto earliest = std::max(left.start + leftMinimum, follows ? 0.0 : right.start - right.in);
    const auto latest = std::min(right.end() - rightMinimum, left.start + (left.sourceLimit() - left.in));
    return earliest <= latest ? std::optional{TimeRange{earliest, latest}} : std::nullopt;
}

inline std::optional<std::pair<Clip, Clip>> rollAudio(Clip left, Clip right, double at, TempoMap timing = {120, {}, {}})
{
    const auto bounds = rollAudioBounds(left, right);
    if (!bounds) return std::nullopt;
    const auto follows = right.loop && right.loop->followsTempo();
    const auto boundary = std::clamp(at, bounds->start, bounds->end);
    const auto shift = boundary - right.start;
    if (shift == 0) return std::nullopt;
    if (shift < 0)
    {
        left = left.section(left.start, boundary, timing);
        if (follows)
        {
            const auto end = right.end();
            right.in = right.sourceTime(shift, timing) - right.loop->begin;
            right.out = right.in + end - boundary;
        }
        else right.in += shift;
        right.start = boundary;
        right.gainEnvelope = offsetClipEnvelope(right.gainEnvelope, shift);
        right.fadeInOffset = std::max(0.0, right.fadeInOffset + shift);
    }
    else
    {
        right = right.section(boundary, right.end(), timing);
        left.out += shift;
        left.fadeOutOffset = std::max(0.0, left.fadeOutOffset - shift);
    }
    left.normalizeFades();
    right.normalizeFades();
    return std::pair{std::move(left), std::move(right)};
}

inline std::optional<Clip> healAudio(const Clip& left, const Clip& right, TempoMap timing = {120, {}, {}})
{
    constexpr double tolerance = 1.0e-7;
    const auto aligned = [=](double first, double second) { return std::abs(first - second) <= tolerance; };
    if (left.source != right.source || left.track != right.track || left.lane != right.lane ||
        !aligned(left.end(), right.start) || !aligned(left.sourceTime(left.duration(), timing), right.sourceTime(0, timing)) ||
        left.gain != right.gain || left.muted != right.muted || left.invertedPolarity != right.invertedPolarity ||
        left.name != right.name || left.syncPoint != right.syncPoint || left.clipGroup != right.clipGroup || left.loop != right.loop ||
        left.offlineFx != right.offlineFx)
        return std::nullopt;
    auto merged = left;
    merged.out = left.loop ? merged.in + right.end() - left.start : right.out;
    merged.fadeOut = right.fadeOut;
    merged.fadeOutOffset = right.fadeOutOffset;
    merged.fadeOutShape = right.fadeOutShape;
    const auto leftPart = merged.section(merged.start, left.end(), timing);
    const auto rightPart = merged.section(left.end(), merged.end(), timing);
    const auto matchingFades = [&](const Clip& expected, const Clip& actual) {
        return aligned(expected.fadeIn, actual.fadeIn) && aligned(expected.fadeInOffset, actual.fadeInOffset) &&
               aligned(expected.fadeOut, actual.fadeOut) && aligned(expected.fadeOutOffset, actual.fadeOutOffset) &&
               (actual.fadeIn == 0 || expected.fadeInShape == actual.fadeInShape) &&
               (actual.fadeOut == 0 || expected.fadeOutShape == actual.fadeOutShape);
    };
    if (!matchingFades(leftPart, left) || !matchingFades(rightPart, right) || rightPart.gainEnvelope != right.gainEnvelope)
        return std::nullopt;
    return merged;
}
}
