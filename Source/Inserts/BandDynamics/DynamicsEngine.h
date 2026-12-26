#pragma once

#include "../BandTools/Crossover.h"

namespace studio
{
class DynamicsEngine
{
public:
    using Split = bandTools::Crossover;
    struct Band
    {
        float threshold, upward, downward, attack, release;
    };
    struct Controls
    {
        float low, high, floor, limit, mix, output;
        std::array<Band, 3> bands;
    };

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>&, const Controls&, bool bypass);
    float gainDb(int band) const { return meters[band].load(std::memory_order_relaxed); }

private:
    struct State
    {
        float power = 0, gainDb = 0, applied = 0;
    };
    struct Law
    {
        float threshold, up, down, attack, release;
    };
    Split crossover;
    std::array<State, 3> states {};
    std::array<std::atomic<float>, 3> meters {};
    juce::SmoothedValue<float> mix, output, floor, limit;
    double rate = 48000;
    float detector = 0;
    bool starting = true;
};
}
