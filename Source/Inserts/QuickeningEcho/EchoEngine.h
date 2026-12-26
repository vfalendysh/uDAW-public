#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace studio::quickening
{
struct Pattern
{
    double seconds = .25;
    float ratio = .75f, semitones = 2;

    bool operator==(const Pattern&) const = default;

    std::array<double, 4> delays() const
    {
        std::array<double, 4> times {};
        double interval = seconds, elapsed = 0;
        for (auto& time : times)
        {
            elapsed += interval;
            time = elapsed;
            interval *= ratio;
        }
        return times;
    }
};

class EchoEngine
{
public:
    // Slowest clock is 25 bpm. 2.4 * (1 + .95 + .95^2 + .95^3) plus 40 ms of grain.
    static constexpr double tailSeconds = 9;
    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>&, Pattern, float feedback, float mix);

private:
    struct Stereo { float left = 0, right = 0; };
    struct Frame { Stereo audio; float attack = 0; };
    struct Tap
    {
        int delay = 0;
        double phase = 0, delta = 0;
    };
    struct Bank
    {
        Pattern pattern;
        std::array<Tap, 4> taps;
    };

    void setPattern(Pattern);
    void capture(Stereo);
    const Frame& read(int delay) const;
    Stereo grain(int delay, double phase) const;
    Stereo echo(Tap&) const;
    Stereo render(Bank&, float feedback) const;

    std::vector<Frame> history;
    Frame silence;
    int head = 0, valid = 0;
    int fadeSamples = 0, remaining = 0;
    double rate = 48000, window = 1920;
    float envelope = 0, release = 0;
    int attackAge = 0, attackSamples = 0;
    Bank current, previous;
    juce::SmoothedValue<float> amount, blend;
};
}
