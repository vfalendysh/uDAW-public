#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

namespace studio
{
class SpectralEngine
{
public:
    static constexpr int order = 10, size = 1 << order, bins = size / 2 + 1, hop = size / 4;
    struct Controls
    {
        float threshold, depth, attack, release, low, high, spread, mix;
    };

    struct Meter
    {
        std::atomic<float> binHz {48000.f / size};
        std::atomic<bool> connected {false};
        std::array<std::atomic<float>, bins> keyDb {}, reductionDb {};
    };

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>&, int channels, int keyChannels, const Controls&, bool bypass);
    const Meter& display() const { return meter; }

private:
    using Frame = std::array<float, size>;
    using Spectrum = std::array<float, bins>;
    void analyse(const Frame&);
    void processFrame(int channels, int keyChannels, const Controls&);

    juce::dsp::FFT fft {order};
    std::array<Frame, 2> input {}, sidechain {}, residual {};
    Frame window {};
    std::array<float, 2 * size> transform {};
    Spectrum octave {}, loss {}, envelope {};
    Meter meter;
    int cursor = 0;
    float hopMs = 0;
};
}
