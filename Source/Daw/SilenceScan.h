#pragma once

#include "Session.h"

struct SilenceScan
{
    std::vector<float> peaks;
    double step = 0, duration = 0;

    static SilenceScan measure(const Clip& clip)
    {
        const auto& source = *clip.source;
        const auto count = source.frameCount();
        const auto first = std::clamp(juce::roundToInt(clip.in * source.rate), 0, count);
        const auto last = std::clamp(juce::roundToInt(clip.out * source.rate), first, count);
        const auto window = std::max(1, juce::roundToInt(0.005 * source.rate));
        SilenceScan result {{}, window / source.rate, clip.duration()};
        result.peaks.reserve(static_cast<size_t>((last - first + window - 1) / window));
        if (source.disk)
        {
            juce::AudioBuffer<float> block(source.channels(), 64 * window);
            for (auto frame = first; frame < last;)
            {
                const auto length = std::min(block.getNumSamples(), last - frame);
                if (!source.readSamples(block, 0, frame, length)) return {};
                for (int offset = 0; offset < length; offset += window)
                    result.peaks.push_back(block.getMagnitude(offset, std::min(window, length - offset)));
                frame += length;
            }
        }
        else
            for (auto frame = first; frame < last; frame += window)
                result.peaks.push_back(source.samples.getMagnitude(frame, std::min(window, last - frame)));
        return result;
    }

    std::vector<TimeRange> keep(float thresholdDb, double gap, double padding) const
    {
        const auto threshold = juce::Decibels::decibelsToGain(thresholdDb);
        std::vector<TimeRange> spans;
        double first = 0;
        for (size_t i = 0; i < peaks.size();)
        {
            if (peaks[i] >= threshold) { ++i; continue; }
            const auto begin = i++;
            while (i < peaks.size() && peaks[i] < threshold) ++i;
            const auto lower = begin * step;
            const auto upper = std::min(duration, i * step);
            if (upper - lower + 1.0e-9 < gap) continue;
            const auto cutStart = begin == 0 ? 0.0 : lower + padding;
            const auto cutEnd = i == peaks.size() ? duration : upper - padding;
            if (cutStart >= cutEnd) continue;
            if (cutStart > first) spans.push_back({first, cutStart});
            first = cutEnd;
        }
        if (first < duration) spans.push_back({first, duration});
        return spans;
    }
};
