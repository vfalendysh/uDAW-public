#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>

namespace studio
{
class CarrierEngine
{
public:
    enum Source { self, synth, noise, external };
    static constexpr int count = 16;
    struct Controls
    {
        float pitch, drive, attack, release, shift, tilt, mix, output;
        int source;
    };
    struct Display
    {
        std::array<std::atomic<float>, count> analysis {}, synthesis {};
        std::atomic<bool> connected {false};
    };

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>&, int channels, int keys, const Controls&, bool bypass);
    const Display& display() const { return meter; }

private:
    struct Filter
    {
        float z1 = 0, z2 = 0;
    };
    struct Band
    {
        std::array<Filter, 2> analysis {}, synthesis {};
        std::array<float, 2> envelope {};
        float level = 0, a = 0, b = 0, c = 0;
        void tune(float frequency);
        float tick(Filter&, float sample) const;
    };
    struct Gate
    {
        int silentSamples = 0;
        float update(float peak, int fadeStart, int fadeLength);
    };

    std::array<Band, count> bands {};
    std::array<juce::SmoothedValue<float>, 4> weights;
    juce::SmoothedValue<float> pitch, drive, shift, mix, gain;
    Display meter;
    Gate voiceGate, keyGate;
    float rate = 48000, phase = 0, meterDecay = 0;
    int hold = 0, fade = 0;
    uint32_t seed = 1;
    bool starting = true;
};
}
