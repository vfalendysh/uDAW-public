#pragma once

#include "MidiPattern.h"
#include <array>
#include <numbers>

class MidiVoiceBank
{
public:
    void reset() { *this = {}; }

    void render(const juce::MidiBuffer& notes, float* left, float* right, int count, double rate)
    {
        int first = 0;
        for (const auto event : notes)
        {
            const auto at = juce::jlimit(first, count, event.samplePosition);
            renderVoices(left, right, first, at, rate);
            apply(event.getMessage());
            first = at;
        }
        renderVoices(left, right, first, count, rate);
    }

private:
    struct Voice
    {
        double phase = 0, frequency = 0;
        float level = 0, velocity = 0;
        int key = -1, channel = 0;
        bool held = false;
    };

    void apply(const juce::MidiMessage& message)
    {
        const auto channel = message.getChannel() - 1;
        if (!juce::isPositiveAndBelow(channel, 16))
            return;
        if (message.isNoteOn())
        {
            auto voice = std::find_if(voices.begin(), voices.end(), [](const Voice& value) { return value.key < 0; });
            if (voice == voices.end())
                voice = std::min_element(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) { return a.level < b.level; });
            const auto key = message.getNoteNumber();
            *voice = {0, juce::MidiMessage::getMidiNoteInHertz(key), 0, message.getFloatVelocity(), key, channel, true};
        }
        else if (message.isNoteOff() || message.isAllNotesOff() || message.isAllSoundOff())
        {
            for (auto& voice : voices)
                if (voice.channel == channel && (!message.isNoteOff() || voice.key == message.getNoteNumber()))
                {
                    voice.held = false;
                    if (message.isAllSoundOff())
                        voice = {};
                }
        }
        else if (message.isSustainPedalOn() || message.isSustainPedalOff())
            sustain[static_cast<size_t>(channel)] = message.isSustainPedalOn();
        else if (message.isPitchWheel())
            bend[static_cast<size_t>(channel)] = (message.getPitchWheelValue() - 8192) / 8192.0;
    }

    void renderVoices(float* left, float* right, int first, int end, double rate)
    {
        const auto attack = static_cast<float>(1 / (0.008 * rate));
        const auto release = static_cast<float>(1 / (0.105 * rate));
        for (auto& voice : voices)
        {
            if (voice.key < 0)
                continue;
            const auto channel = static_cast<size_t>(voice.channel);
            const bool held = voice.held || sustain[channel];
            const auto phaseStep = voice.frequency * std::exp2(bend[channel] / 6) / rate;
            for (int i = first; i < end; ++i)
            {
                voice.level = held ? std::min(1.0f, voice.level + attack) : std::max(0.0f, voice.level - release);
                constexpr auto tau = 2 * std::numbers::pi;
                const auto angle = voice.phase * tau;
                const auto sample = static_cast<float>(std::sin(angle) + 0.22 * std::sin(angle * 2)) * voice.level * voice.velocity * 0.16f;
                left[i] += sample;
                right[i] += sample;
                voice.phase += phaseStep;
                voice.phase -= std::floor(voice.phase);
            }
            if (!held && voice.level <= 0)
                voice = {};
        }
    }

    std::array<Voice, 32> voices;
    std::array<bool, 16> sustain {};
    std::array<double, 16> bend {};
};
