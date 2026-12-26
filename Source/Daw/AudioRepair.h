#pragma once

#include "Session.h"

namespace studio
{
inline juce::String repairShortAudioRegion(Clip& clip, TimeRange region, int64_t available) try
{
    if (clip.loop) return "Bake the audio loop before processing its samples.";
    if (!clip.validSourceBounds() || !region.valid() || region.start < clip.start || region.end > clip.end() || region.length() > 0.05 + 1e-9)
        return "Select up to 50 ms inside the clip to repair.";
    const auto& dry = *clip.source;
    const auto rate = dry.rate;
    const auto first = static_cast<int>(std::floor(clip.in * rate));
    const auto frames = std::min(dry.samples.getNumSamples(), static_cast<int>(std::ceil(clip.out * rate))) - first;
    const auto offset = first / rate;
    const auto sampleAt = [&](double time) {
        return static_cast<int>(std::llround((clip.in + time - clip.start - offset) * rate));
    };
    const auto begin = sampleAt(region.start);
    const auto end = sampleAt(region.end);
    if (begin <= 0 || end <= begin || end >= frames)
        return "Leave a sample on either side of the repair range.";
    const auto channels = dry.samples.getNumChannels();
    const auto bytes = static_cast<int64_t>(frames) * channels * static_cast<int64_t>(sizeof(float));
    if (bytes > available || bytes > (1LL << 30) - 4096) return "There is not enough audio memory for this edit.";
    auto source = std::make_shared<AudioSource>();
    source->name = clip.displayName().substring(0, 180) + " (Repaired)";
    source->rate = rate;
    source->format = "Rendered WAV";
    source->bitDepth = 32;
    source->floatingPoint = true;
    source->samples.setSize(channels, frames);
    for (int channel = 0; channel < channels; ++channel)
    {
        source->samples.copyFrom(channel, 0, dry.samples, channel, first, frames);
        auto* samples = source->samples.getWritePointer(channel);
        const auto before = samples[begin - 1];
        const auto after = samples[end];
        for (int frame = begin; frame < end; ++frame)
            samples[frame] = juce::jmap(static_cast<float>(frame - begin + 1) / (end - begin + 1), before, after);
    }
    Session::buildPeaks(*source);
    clip.source = std::move(source);
    clip.in -= offset;
    clip.out = std::min(clip.out - offset, clip.source->duration());
    if (clip.syncPoint && (*clip.syncPoint < offset || *clip.syncPoint > offset + clip.source->duration())) clip.syncPoint.reset();
    if (clip.syncPoint) *clip.syncPoint -= offset;
    clip.offlineFx.reset();
    clip.compound.reset();
    return {};
}
catch (const std::bad_alloc&)
{
    return "Could not allocate audio for this edit.";
}
}
