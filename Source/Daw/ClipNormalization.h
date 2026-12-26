#pragma once

#include "Mixer.h"

namespace studio
{
inline juce::String normalizeClipPeak(Clip& clip, double targetDb, TempoMap timing)
{
    if (!clip.validSourceBounds() || !std::isfinite(targetDb) || targetDb < -60 || targetDb > 0)
        return "Choose a peak level between -60 and 0 dBFS.";
    auto reference = clip;
    reference.gain = 1;
    reference.muted = false;
    const auto rate = reference.source->rate;
    const auto first = std::llround(reference.start * rate);
    const auto frames = std::llround(reference.end() * rate) - first;
    std::array<float, Mixer::blockSize> left, right;
    float peak = 0;
    for (int64_t at = 0; at < frames; at += Mixer::blockSize)
    {
        const auto count = static_cast<int>(std::min<int64_t>(Mixer::blockSize, frames - at));
        std::fill_n(left.data(), count, 0.0f);
        std::fill_n(right.data(), count, 0.0f);
        if (const auto error = Mixer::renderClip(reference, left.data(), right.data(), count, first + at, rate, timing);
            error.isNotEmpty()) return error;
        for (int sample = 0; sample < count; ++sample)
            peak = std::max({peak, std::abs(left[static_cast<size_t>(sample)]), std::abs(right[static_cast<size_t>(sample)])});
    }
    if (peak > 1e-12f)
        clip.gain = std::min(Clip::maxGain, juce::Decibels::decibelsToGain(static_cast<float>(targetDb)) / peak);
    return {};
}
}
