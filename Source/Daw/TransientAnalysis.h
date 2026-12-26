#pragma once

#include "MasterSpectrum.h"

namespace studio
{
struct TransientAttack
{
    double time = 0;
    float strength = 0;
};

// Identical onset thresholds for the timeline render and the live mixer tap.
// Retain incomplete 5 ms windows across callbacks, regardless of block size.
class TransientDetector
{
public:
    explicit TransientDetector(double sampleRate)
        : rate(sampleRate), hop(std::max(1, static_cast<int>(sampleRate) / 200)) {}

    static constexpr double minimumInterval = 0.045;

    template<class Emit>
    void add(float left, float right, int64_t frame, Emit&& emit)
    {
        const auto amplitude = std::max(std::abs(left), std::abs(right));
        if (amplitude > peak)
        {
            peak = amplitude;
            peakFrame = frame;
        }
        if (++samples != hop) return;
        if (peak >= std::max({0.01f, baseline * 1.7f, previous * 1.4f}) && peak - previous > 0.006f)
        {
            if (peakFrame >= 0 && (lastFrame < 0 || peakFrame - lastFrame >= rate * minimumInterval))
            {
                emit(TransientAttack{static_cast<double>(peakFrame) / rate, std::clamp(peak - baseline, 0.0f, 1.0f)});
                lastFrame = peakFrame;
            }
        }
        baseline = baseline * 0.94f + peak * 0.06f;
        previous = peak;
        peak = 0;
        samples = 0;
    }

private:
    double rate;
    int hop, samples = 0;
    int64_t peakFrame = 0, lastFrame = -1;
    float previous = 0, baseline = 0, peak = 0;
};

// The waveform may cover less than one UI refresh at high sample rates.
// Publish a bounded history with each analysis tap, separate from FFT-only snapshots.
struct TrackAnalysisSnapshot : MasterSpectrum::Snapshot
{
    static constexpr double historySeconds = 8.0;
    static constexpr size_t capacity = static_cast<size_t>(historySeconds / TransientDetector::minimumInterval) + 1;
    std::array<TransientAttack, capacity> attacks {};
    size_t attackCount = 0;
    double analysisTime = 0;
};
}
