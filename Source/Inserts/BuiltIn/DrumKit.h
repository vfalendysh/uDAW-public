#pragma once

#include "../../Daw/MidiPattern.h"
#include <array>
#include <numbers>

class DrumKit
{
public:
    static constexpr double tailSeconds = 1.15;

    void reset() { voices = {}; serial = 0; }

    void render(const juce::MidiBuffer& events, float* left, float* right, int count, double rate)
    {
        int rendered = 0;
        for (const auto event : events)
        {
            const auto sample = juce::jlimit(rendered, count, event.samplePosition);
            renderHits(left, right, rendered, sample, rate);
            const auto message = event.getMessage();
            if (message.isNoteOn()) hit(message.getNoteNumber(), message.getFloatVelocity(), message.getChannel());
            else if (message.isAllSoundOff())
            {
                for (auto& voice : voices)
                    if (voice.channel == message.getChannel()) voice = {};
                if (std::none_of(voices.begin(), voices.end(), [](const Voice& v) { return v.velocity != 0; })) serial = 0;
            }
            rendered = sample;
        }
        renderHits(left, right, rendered, count, rate);
    }

private:
    enum class Sound { kick, snare, hat, openHat, crash, lowTom, midTom, highTom };
    struct Voice
    {
        Sound sound = Sound::kick;
        double phase = 0;
        float velocity = 0, slowNoise = 0;
        unsigned int noise = 0;
        int samples = 0, channel = 0;
    };

    static Sound soundFor(int key)
    {
        switch (key)
        {
            case 35: case 36: return Sound::kick;
            case 38: case 40: return Sound::snare;
            case 46: return Sound::openHat;
            case 49: case 51: case 57: return Sound::crash;
            case 41: case 43: case 45: return Sound::lowTom;
            case 47: case 48: return Sound::midTom;
            case 50: return Sound::highTom;
            default: return Sound::hat;
        }
    }

    void hit(int key, float velocity, int channel)
    {
        const auto sound = soundFor(key);
        if (sound == Sound::hat)
            for (auto& voice : voices)
                if (voice.sound == Sound::openHat)
                    voice = {};
        auto slot = std::find_if(voices.begin(), voices.end(), [](const Voice& voice) { return voice.velocity == 0; });
        if (slot == voices.end())
            slot = std::max_element(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) { return a.samples < b.samples; });
        *slot = {sound, 0, velocity, 0, 0x61c88647u ^ (++serial * 1664525u), 0, channel};
    }

    void renderHits(float* left, float* right, int first, int end, double rate)
    {
        constexpr auto tau = 2.0 * std::numbers::pi;
        constexpr std::array durations {0.5, 0.42, 0.12, 0.55, tailSeconds, 0.44, 0.36, 0.29};
        for (auto& hit : voices)
        {
            if (hit.velocity == 0)
                continue;
            const auto duration = durations[static_cast<size_t>(hit.sound)];
            for (int i = first; i < end; ++i)
            {
                const auto t = hit.samples++ / rate;
                if (t >= duration)
                {
                    hit = {};
                    break;
                }
                hit.noise = 1664525u * hit.noise + 1013904223u;
                const auto noise = static_cast<float>((hit.noise >> 8) / 8388608.0 - 1);
                hit.slowNoise += 0.20f * (noise - hit.slowNoise);
                const auto high = noise - hit.slowNoise;
                float sample = 0;
                if (hit.sound == Sound::kick)
                {
                    hit.phase += tau * (47 + 105 * std::exp(-t * 48)) / rate;
                    sample = static_cast<float>(0.77 * std::sin(hit.phase) * std::exp(-t * 11) + 0.10 * high * std::exp(-t * 75));
                }
                else if (hit.sound == Sound::snare)
                    sample = static_cast<float>(0.43 * high * std::exp(-t * 19) + 0.28 * std::sin(t * tau * 176) * std::exp(-t * 30));
                else if (hit.sound == Sound::hat || hit.sound == Sound::openHat || hit.sound == Sound::crash)
                {
                    const auto decay = hit.sound == Sound::hat ? 48 : hit.sound == Sound::openHat ? 13 : 5;
                    sample = static_cast<float>(0.24 * high * std::exp(-t * decay));
                }
                else
                {
                    const auto pitch = hit.sound == Sound::lowTom ? 92 : hit.sound == Sound::midTom ? 122 : 158;
                    hit.phase += tau * (pitch + 37 * std::exp(-t * 48)) / rate;
                    sample = static_cast<float>(0.42 * std::sin(hit.phase) * std::exp(-t * 14) + 0.07 * noise * std::exp(-t * 31));
                }
                const auto attack = static_cast<float>(std::min(1.0, t * 1300));
                const auto gain = sample * hit.velocity * attack * 0.7f;
                const auto spread = hit.sound == Sound::hat || hit.sound == Sound::openHat ? 0.86f : 1.0f;
                left[i] += gain * spread;
                right[i] += gain;
            }
        }
    }

    std::array<Voice, 24> voices;
    unsigned int serial = 0;
};
