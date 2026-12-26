#pragma once

#include "../CreativeMotion/StereoHistory.h"

namespace studio::repeat
{
struct Settings
{
    bool oneShot = true;
    double grid = 1, tighten = 0, fade = 0;
    float decay = 0, mix = 1;

    double length(int index) const { return grid * (1 - tighten * index / 8); }
};

class RepeatEngine
{
public:
    // Eight quarter notes at 25 bpm plus the final release.
    static constexpr double tailSeconds = 19.25;

    void prepare(double sampleRate);
    void discard();
    void rebase(double shift) { boundary += shift; }
    void process(juce::AudioBuffer<float>&, Settings, double beat, double advance, bool fire, bool held);
    int activeHit() const { return hit; }

private:
    using Stereo = std::array<float, 2>;
    void release();
    void startHit(Settings, double advance);
    Stereo render(Stereo dry, double remaining);

    // Freeze one ring by swapping indices. The other keeps recording live
    // input so the next launch cannot capture the previous wet signal.
    std::array<creative::StereoHistory, 2> capture;
    int write = 0, sourceFrames = 0;
    int hit = -1, age = 0, fade = 0, releaseLeft = 0;
    bool armed = false, oneShot = false;
    double rate = 48000, boundary = 0;
    float level = 1;
    Stereo last {};
    juce::SmoothedValue<float> blend;
};
}
