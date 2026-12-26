#pragma once

#include "../CreativeMotion/StereoHistory.h"

namespace studio::tape
{
enum class Gesture { stop, forward, reverse, scratch };

struct Motion
{
    Gesture gesture = Gesture::stop;
    double seconds = .5, speed = 1, fadeSeconds = .012;
};

double speedAt(Gesture, double speed, double fraction);

class TapeTransport
{
public:
    // At most 2.4 seconds of motion over twice that length of captured audio.
    static constexpr double tailSeconds = 7.25;

    void prepare(double sampleRate);
    void discard();
    void process(juce::AudioBuffer<float>&, Motion, bool fire, bool held, float mix);
    float progress() const;

private:
    using Stereo = std::array<float, 2>;
    struct Voice
    {
        Gesture gesture = Gesture::stop;
        double speed = 1;
        int age = 0, duration = 0, fade = 1;
    };

    void launch(Motion);
    Stereo render(Voice&, Stereo dry, bool held) const;
    Stereo read(double delay) const;

    creative::StereoHistory history;
    Voice current, outgoing;
    juce::SmoothedValue<float> blend;
    double rate = 48000;
};
}
