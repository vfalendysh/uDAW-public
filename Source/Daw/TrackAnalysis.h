#pragma once

#include "ExportLoudness.h"
#include "TransientAnalysis.h"

namespace studio
{
class TrackAnalysis
{
public:
    explicit TrackAnalysis(double rate) : rate(rate), loudness(rate, false), detector(rate) {}

    void add(float* left, float* right, int count, int64_t first)
    {
        if (endSample != first) resetAttacks();
        contiguous = endSample == first ? std::min(static_cast<int>(MasterSpectrum::frames), contiguous + count) : count;
        endSample = first + count;
        for (int sample = 0; sample < count; ++sample)
        {
            if (!std::isfinite(left[sample])) left[sample] = 0;
            if (!std::isfinite(right[sample])) right[sample] = 0;
            detector.add(left[sample], right[sample], first + sample, [this](TransientAttack attack) {
                attacks[nextAttack] = attack;
                nextAttack = (nextAttack + 1) % attacks.size();
                attackCount = std::min(attackCount + 1, attacks.size());
            });
        }
        float* channels[] {left, right};
        juce::AudioBuffer<float> buffer(channels, 2, count);
        loudness.add(buffer, count);
        const auto peaks = signal.append(channels, 2, count);
        for (size_t i = 0; i < peaks.size(); ++i)
            intervalPeaks[i] = std::max(intervalPeaks[i], peaks[i]);
    }

    void clear(bool keepLoudness = false)
    {
        signal.clear();
        resetAttacks();
        contiguous = 0;
        if (!keepLoudness) loudness.reset();
        intervalPeaks = {};
    }

    void read(TrackAnalysisSnapshot& result)
    {
        signal.copySnapshot(result, rate);
        result.endSample = contiguous >= static_cast<int>(MasterSpectrum::frames) ? endSample : 0;
        result.analysisTime = contiguous > 0 ? std::max(0.0, endSample / rate) : 0.0;
        result.attackCount = attackCount;
        const auto first = (nextAttack + attacks.size() - attackCount) % attacks.size();
        const auto beforeWrap = std::min(attackCount, attacks.size() - first);
        std::copy_n(attacks.begin() + first, beforeWrap, result.attacks.begin());
        std::copy_n(attacks.begin(), attackCount - beforeWrap, result.attacks.begin() + beforeWrap);
        result.intervalPeaks = std::exchange(intervalPeaks, {});
        const auto reading = loudness.live();
        result.momentaryLufs = reading.momentary;
        result.shortTermLufs = reading.shortTerm;
        result.truePeakDb = reading.truePeak;
    }

private:
    void resetAttacks()
    {
        detector = TransientDetector(rate);
        attackCount = nextAttack = 0;
    }

    const double rate;
    MasterSpectrum signal;
    int contiguous = 0;
    int64_t endSample = 0;
    StereoLoudnessMeter loudness;
    TransientDetector detector;
    std::array<TransientAttack, TrackAnalysisSnapshot::capacity> attacks {};
    size_t nextAttack = 0, attackCount = 0;
    std::array<float, 2> intervalPeaks {};
};
}
