#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>

namespace studio::bandTools
{
// One stereo sample per call. Sum the first count lanes to recover dry().
// Configure once per block using the first count - 1 ascending cutoffs in Hz.
// The FFT and all storage are owned by the processor, never by a callback.
class Crossover
{
public:
    static constexpr int capacity = 6, latency = 1024;
    using Stereo = std::array<float, 2>;
    using Frame = std::array<Stereo, capacity>;
    using Cutoffs = std::array<float, capacity - 1>;

    void prepare(double sampleRate);
    void reset();
    void configure(int count, Cutoffs frequencies);
    Frame process(float left, float right);
    Stereo dry() const { return delayed; }

private:
    static constexpr int hop = latency / 4, bins = latency / 2 + 1;
    using Buffer = std::array<float, latency>;
    using Spectrum = std::array<float, bins>;
    void renderFrame();

    juce::dsp::FFT fft {10};
    Buffer window {};
    std::array<Buffer, 2> input {};
    std::array<std::array<Buffer, 2>, capacity - 1> output {};
    std::array<float, 2 * latency> transform {}, scratch {};
    std::array<Spectrum, capacity - 1> masks {};
    Stereo delayed {};
    Cutoffs target {180, 1200, 4500, 7200, 12000}, cutoff {};
    int bands = 4, cursor = 0;
    float binHz = 0, smoothing = 0;
    bool starting = true;
};
}
