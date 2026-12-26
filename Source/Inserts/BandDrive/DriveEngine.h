#pragma once

#include "../BandTools/Crossover.h"

namespace studio
{
class DriveEngine
{
public:
    using Split = bandTools::Crossover;
    static constexpr int latency = Split::latency + 1;
    enum Circuit { clean, round, soft, clip, fold, modes };
    struct Controls
    {
        int count;
        Split::Cutoffs cutoffs;
        std::array<float, 6> drive;
        std::array<int, 6> circuit;
        float mix, output;
    };

    void prepare(double rate);
    void reset();
    void process(juce::AudioBuffer<float>&, const Controls&, bool bypass);
    float peak(int band) const { return peaks[band].load(std::memory_order_relaxed); }

private:
    using Ramp = juce::SmoothedValue<float>;
    struct Lane
    {
        Ramp gain;
        std::array<Ramp, modes> weights;
        Split::Stereo previous {}, previousDelta {};
        float peak = 0;
    };
    std::array<Lane, 6> lanes;
    std::array<std::atomic<float>, 6> peaks {};
    Split crossover;
    Split::Stereo dry {};
    Ramp mix, output, topology;
    int count = 0, settling = 0;
    float decay = 0;
};
}
