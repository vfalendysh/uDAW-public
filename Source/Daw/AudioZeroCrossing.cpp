#include "AudioZeroCrossing.h"
#include <new>

namespace studio
{
std::optional<int> nearestZeroCrossing(const juce::AudioBuffer<float>& samples, double desiredFrame,
                                       int firstBoundary, int lastBoundary, int radius)
{
    const auto channels = samples.getNumChannels();
    if (channels < 1 || channels > 2 || !std::isfinite(desiredFrame) || radius < 0) return {};
    const auto first = std::max({1.0, static_cast<double>(firstBoundary), std::ceil(desiredFrame - radius)});
    const auto last = std::min({static_cast<double>(samples.getNumSamples() - 1),
                                static_cast<double>(lastBoundary), std::floor(desiredFrame + radius)});
    if (first > last) return {};

    std::optional<int> closest;
    auto distance = std::numeric_limits<double>::infinity();
    for (int frame = static_cast<int>(first); frame <= static_cast<int>(last); ++frame)
    {
        bool compatible = true, crosses = false;
        for (int channel = 0; channel < channels; ++channel)
        {
            const auto a = samples.getSample(channel, frame - 1);
            const auto b = samples.getSample(channel, frame);
            if (a == 0.f && b == 0.f) continue;
            if (!std::isfinite(a) || !std::isfinite(b) || (a < 0.f && b < 0.f) || (a > 0.f && b > 0.f))
            {
                compatible = false;
                break;
            }
            crosses = true;
        }
        const auto gap = std::abs(desiredFrame - frame);
        if (compatible && crosses && gap < distance)
        {
            closest = frame;
            distance = gap;
        }
    }
    return closest;
}

std::optional<double> nearestClipZeroCrossing(const Clip& clip, double requested, TimeRange allowed, TempoMap timing) try
{
    if (!clip.source || !std::isfinite(requested) || !std::isfinite(allowed.start) || !std::isfinite(allowed.end) ||
        requested < allowed.start || requested > allowed.end)
        return {};
    const auto& source = *clip.source;
    if (!std::isfinite(source.rate) || source.rate <= 0 || source.frameCount() < 2) return {};

    const auto sourceAt = [&](double time) { return clip.sourceOffset(time - clip.start, timing); };
    const auto unwrapped = sourceAt(requested);
    const auto cycle = clip.loop ? unwrapped - clip.loop->sourceTime(unwrapped) : 0.0;
    const auto desired = (unwrapped - cycle) * source.rate;
    if (!std::isfinite(desired)) return {};
    const auto radius = static_cast<int>(std::clamp(std::floor(source.rate * 0.002), 1.0, 1024.0));
    auto first = std::max({1.0, std::ceil(desired - radius), std::ceil((sourceAt(allowed.start) - cycle) * source.rate)});
    auto last = std::min({static_cast<double>(source.frameCount() - 1), std::floor(desired + radius),
                          std::floor((sourceAt(allowed.end) - cycle) * source.rate)});
    if (clip.loop)
    {
        // The adjacent samples must both belong to the same loop cycle.
        first = std::max(first, std::ceil(clip.loop->begin * source.rate) + 1);
        last = std::min(last, std::ceil(clip.loop->end * source.rate) - 1);
    }
    if (!std::isfinite(first) || !std::isfinite(last) || first > last) return {};
    const auto low = static_cast<int>(first), high = static_cast<int>(last);

    std::optional<int> crossing;
    if (source.disk)
    {
        const auto start = low - 1;
        juce::AudioBuffer<float> window(source.channels(), high - start + 1);
        if (!source.readSamples(window, 0, start, window.getNumSamples())) return {};
        if (const auto local = nearestZeroCrossing(window, desired - start, low - start, high - start, radius))
            crossing = *local + start;
    }
    else
        crossing = nearestZeroCrossing(source.samples, desired, low, high, radius);
    if (!crossing) return {};

    const auto phase = *crossing / source.rate + cycle - clip.in;
    const auto result = clip.loop && clip.loop->followsTempo()
        ? timing.timeAtQuarter(timing.quarterAtTime(clip.start) + phase / clip.loop->sourceSecondsPerBeat())
        : clip.start + phase;
    return result >= allowed.start - 1.e-10 && result <= allowed.end + 1.e-10 ? std::optional{result} : std::nullopt;
}
catch (const std::bad_alloc&) { return {}; }
}
