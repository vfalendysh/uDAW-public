#pragma once

#include "VowelPatch.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace studio::vowel
{
class Engine
{
public:
    static constexpr int polyphony = 10, layers = 10;
    void prepare(double sampleRate);
    void reset();
    void render(juce::AudioBuffer<float>&, const juce::MidiBuffer&, const Patch&);
    int sounding() const { return activeNotes.load(std::memory_order_relaxed); }

private:
    struct Channel
    {
        int lastNote = -1, program = -1;
        float bend = 0, wheel = 0, pressure = 0, air = 0, expression = 1, vowel = -1;
        bool pedal = false;
    };

    struct Resonator
    {
        float a = 0, b = 0, c = 0, scale = 0;
        std::array<float, 2> z1 {}, z2 {};
        void tune(float hz, float width, float gain, float rate);
        float tick(float input, int side);
    };

    struct Voice
    {
        juce::ADSR amp;
        juce::SmoothedValue<float> note;
        std::array<Resonator, formantCount> filters {};
        std::array<float, layers> phase {};
        int key = -1, channel = 0, update = 0;
        uint64_t order = 0;
        uint32_t seed = 1;
        float lfo = 0, level = 0, pressure = 0, shape = 0, expression = 1;
        bool down = false;

        void start(int, int, float, const Channel&, const Patch&, float, uint64_t);
        void tune(const Patch&, float);
        void play(juce::AudioBuffer<float>&, int, int, const Channel&, const Patch&, float);
    };

    void event(const juce::MidiMessage&, const Patch&);
    void play(juce::AudioBuffer<float>&, int, int, const Patch&);
    Voice& allocate(int channel, int note);
    static const Patch& patchFor(const Channel&, const Patch&);

    std::array<Voice, polyphony> voices;
    std::array<Channel, 16> channels;
    std::atomic<int> activeNotes {0};
    uint64_t serial = 0;
    float rate = 48000;
};
}
