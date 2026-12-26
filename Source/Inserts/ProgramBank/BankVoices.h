#pragma once

#include "BankCatalog.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

namespace studio::programBank
{
struct Controls
{
    int program;
    float brightness, attack, release, width, gain;
};

struct Display
{
    std::array<std::atomic<float>, 16> levels {};
    std::array<std::atomic<int>, 16> programs {};
    std::atomic<int> focus {-1};
};

class Voices
{
public:
    void prepare(double sampleRate);
    void reset();
    void process(juce::AudioBuffer<float>&, const juce::MidiBuffer&, Controls);
    const Display& display() const { return meter; }

private:
    struct Channel
    {
        int program = -1;
        float volume = 1, expression = 1, pan = 0, modulation = 0, bend = 1;
        bool pedal = false;
    };

    struct Voice
    {
        int channel = -1, note = 0;
        const Drum* drum = nullptr;
        const Program* patch = nullptr;
        bool held = true, releasing = false;
        float level = 0, gain = 0, pan = 0, attack = 0, decay = 0, release = 0;
        float transient = 1, soften = 0, detune = 0, colour = 0;
        float noiseLow = 0, phase = 0, motion = 0;
        float step = 0;
        std::array<float, 6> phases {}, weights {};
        int age = 0;
        uint32_t seed = 0;
    };

    void handle(const juce::MidiMessage&, Controls);
    void start(int channel, int key, float velocity, Controls);
    void render(float* left, float* right, int first, int end, Controls);
    float tonal(Voice&, float step, float vibrato, float brightness);
    float strike(Voice&);
    static float noise(Voice&);
    float sine(float phase) const;
    float tick = 1.f / 48000;
    std::array<Voice, 64> voices {};
    std::array<Channel, 16> channels {};
    std::array<float, 16> levels {};
    std::array<float, 2049> wave {};
    Display meter;
};
}
