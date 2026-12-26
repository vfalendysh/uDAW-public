#pragma once

#include "SoundDesign.h"
#include <juce_audio_basics/juce_audio_basics.h>

class SampleVoices
{
public:
    void reset();
    void render(const SampleInstrument&, const juce::MidiBuffer&, float* left, float* right, int count, double rate);

private:
    struct Voice
    {
        double position = 0, end = 0, step = 0;
        float gain = 0, envelope = 0;
        int key = -1, channel = 0;
        bool releasing = false;
        std::array<double, 2> grainOrigin {};
        int grainFrame = 0;
        const AudioSource* source = nullptr;
        double regionStart = 0, regionLength = 0;
        float leftGain = 1, rightGain = 1;
        int choke = 0;
        bool reverse = false;
        float lowLeft = 0, lowRight = 0;
        double filter = 0, filterStep = 0;
        int filterFrames = 0;
    };
    void trigger(const juce::MidiMessage&, double rate);
    void triggerPad(const SamplerPad&, const juce::MidiMessage&, double rate);
    Voice& allocateVoice();
    void mix(float* left, float* right, int first, int end, double rate);

    std::array<Voice, 24> voices;
    SampleInstrument patch;
};
