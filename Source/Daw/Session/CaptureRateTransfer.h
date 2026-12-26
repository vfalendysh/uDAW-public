#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace studio
{
// Recording timestamps still use the nearest destination frame. Keep the
// source samples around a callback boundary until both sides are available.
class CaptureRateTransfer
{
public:
    using Audio = std::array<const float*, 2>;

    explicit CaptureRateTransfer(bool dry) : dryOnly(dry) {}

    template<class Sample>
    void convert(int channel, float* output, int frames, int recordingStart,
                 int workingStart, int workingFrames, double step, Sample sample)
    {
        if (workingFrames == 0) return;
        auto& history = past[channel];
        const auto first = sample(0);
        for (int i = 0; i < tailFrames; ++i)
            tail[channel][i] = std::lerp(tail[channel][i], first, weights[i]);

        const auto read = [&](int at) {
            if (at >= 0) return sample(std::min(at, workingFrames - 1));
            if (history.count == 0) return first;
            return history.samples[historyFrames + std::max(at, -history.count)];
        };
        for (int i = 0; i < frames; ++i)
        {
            const double position = (recordingStart + i) * step - workingStart;
            const auto lower = static_cast<int>(std::floor(position));
            output[i] = std::lerp(read(lower), read(lower + 1), static_cast<float>(position - lower));
        }

        const auto copied = std::min(historyFrames, workingFrames);
        std::move(history.samples.begin() + copied, history.samples.end(), history.samples.begin());
        for (int i = 0; i < copied; ++i)
            history.samples[historyFrames - copied + i] = sample(workingFrames - copied + i);
        history.count = std::min(historyFrames, history.count + copied);
    }

    int stage(Audio audio, int channels, int frames, int recordingStart, int workingEnd, double step)
    {
        int ready = frames;
        while (ready > 0 && (recordingStart + ready - 1) * step > workingEnd - 1) --ready;
        tailStart = recordingStart + ready;
        tailFrames = frames - ready;
        for (int i = 0; i < tailFrames; ++i)
        {
            weights[i] = static_cast<float>((tailStart + i) * step - (workingEnd - 1));
            for (int channel = 0; channel < channels; ++channel)
                tail[channel][i] = audio[channel][ready + i];
        }
        return ready;
    }

    Audio pending() const { return {tail[0].data(), tail[1].data()}; }
    int pendingStart() const { return tailStart; }
    int pendingFrames() const { return tailFrames; }
    void clearTail() { tailFrames = 0; }
    void clearHistory() { past = {}; }
    const bool dryOnly;

private:
    // The supported working and recording rates span 44.1 to 192 kHz.
    static constexpr int historyFrames = 8;
    struct History
    {
        std::array<float, historyFrames> samples {};
        int count = 0;
    };

    std::array<History, 2> past {};
    std::array<std::array<float, historyFrames>, 2> tail {};
    std::array<float, historyFrames> weights {};
    int tailStart = 0, tailFrames = 0;
};
}
