#pragma once

#include "BoardControls.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace studio::smoozy
{
class BoardEngine
{
public:
    using Stereo = std::array<float, 2>;
    void prepare(double sampleRate);
    void reset();
    void configure(const Sound&);
    Stereo process(Stereo);

private:
    using Ramp = juce::SmoothedValue<float>;
    using Scene = std::array<Ramp, controlCount>;

    struct Ring
    {
        void prepare(double samples);
        void reset();
        float read(float distance) const;
        void push(float value);

        std::vector<float> data;
        std::size_t position = 0, written = 0;
    };

    struct Lane
    {
        float compTone = 0, previousCut = 0, cutBass = 0, cutTreble = 0, cutDc = 0;
        float previousSun = 0, sunBass = 0, sunTreble = 0, sunDc = 0;
        float previousGold = 0, goldBass = 0, goldTreble = 0, goldDc = 0;
        float echoTone = 0, reverbSpring = 0;
        Ring echo, reverbFeed, reverbPitch;
    };

    Stereo processDrives(Stereo, const Sound&);
    Stereo processEcho(Stereo, const Sound&);
    Stereo processRoom(Stereo, const Sound&);
    void updateRoom(int mode, float time, float tone);

    std::array<Lane, 2> lanes;
    std::array<Ring, 8> tank;
    std::array<float, 8> tankColour {}, tankLength {}, tankGain {};
    std::array<Ramp, 8> tankTime;
    std::array<float, controlCount> values {};
    Scene smooth;
    Ramp echoOutput, roomDamping;
    double rate = 48000;
    float compEnvelope = 0, roomEnvelope = 0;
    float dc = 0, bass = 0, treble = 0, fast = 0, pickupSlow = 0, pickupFast = 0, compColour = 0;
    float delayPole = 0, phase = 0, roomPhase = 0, echoPitch = 0, roomPitch = 0;
    bool first = true;
};
}
