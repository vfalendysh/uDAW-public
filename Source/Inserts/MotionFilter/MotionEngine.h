#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>

namespace studio
{
class MotionEngine
{
public:
    enum Source { manual, tempo, input, sidechain };
    struct Controls
    {
        float sweep, depth, resonance, sensitivity, attack, release, mix;
        int source;
        double beats, bpm;
    };
    struct Response
    {
        float sweep, cutoff, mix, q, rate;
        float magnitude(float hz) const;
    };

    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>&, int channels, int keys, const Controls&,
                 juce::Optional<double> ppq, bool bypass);
    Response response() const;
    Response manualResponse(float sweep, float resonance, float mix) const;
    bool keyConnected() const { return hasKey.load(std::memory_order_relaxed); }

private:
    struct Filter
    {
        float first = 0, second = 0;
        float tick(float x, float g, float damping, bool highpass);
    };

    static float blend(float position);

    std::array<Filter, 2> lowPass {}, highPass {};
    double phase = 0;
    float rate = 48000, smoothing = 0, position = 0, q = .707f, mix = 1;
    float inputFollower = 0, keyFollower = 0;
    bool starting = true;
    std::atomic<bool> hasKey {false};
    std::atomic<float> meterPosition {0}, meterRate {48000}, meterMix {1}, meterQ {.707f};
};
}
