#pragma once

#include "PedalboardExtras.h"

namespace studio
{
class PedalboardSquareSynth
{
public:
    void process(juce::AudioBuffer<float>& audio, const PedalboardExtras::Values& v, double rate)
    {
        const auto lowPass = pole(630, rate), highPass = pole(30, rate);
        const auto colour = pole(v[5], rate);
        const auto rise = pole(92, rate), fall = pole(7, rate);
        const auto glide = pole(95, rate);
        constexpr std::array octaves {0.25, 0.5, 1.0, 2.0};
        const std::array voices {v[1] * 0.01f, v[2] * 0.01f, v[3] * 0.01f, v[4] * 0.01f};
        auto voiceTotal = 0.0f;
        for (auto level : voices) voiceTotal += level;
        const auto level = juce::Decibels::decibelsToGain(v[0]) / std::max(1.0f, voiceTotal);
        const auto maximumPeriod = static_cast<int>(rate / 37);
        const auto minimumPeriod = std::max(2, static_cast<int>(rate / 1250));
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            const auto input = (left[frame] + right[frame]) * 0.5f;
            const auto filtered = follow(detectorLow, input, lowPass);
            const auto detector = filtered - follow(detectorDc, filtered, highPass);
            const auto peak = std::abs(detector);
            follow(envelope, peak, peak > envelope ? rise : fall);
            sinceEdge = std::min(sinceEdge + 1, maximumPeriod + 1);
            const auto trigger = std::max(0.0017f, 0.18f * envelope);
            if (detector < -trigger) armed = true;
            if (armed && detector > trigger)
            {
                if (sinceEdge >= minimumPeriod && sinceEdge <= maximumPeriod)
                {
                    if (previousPeriod > 0 && std::abs(sinceEdge - previousPeriod) <= 0.12 * previousPeriod)
                        target = 2.0 / (sinceEdge + previousPeriod);
                    previousPeriod = sinceEdge;
                }
                else previousPeriod = 0;
                sinceEdge = 0;
                armed = false;
            }
            if (sinceEdge > maximumPeriod) target = 0;
            if (target > 0 && increment == 0) increment = target;
            if (target > 0) increment += glide * (target - increment);
            follow(outputEnvelope, target > 0 ? std::min(0.9f, envelope * 2.1f) : 0.0f, target > 0 ? rise : fall);
            auto signal = 0.0f;
            if (increment > 0)
                for (size_t voice = 0; voice < voices.size(); ++voice)
                {
                    const auto step = increment * octaves[voice];
                    auto& at = phase[voice];
                    const auto otherEdge = at < 0.5 ? at + 0.5 : at - 0.5;
                    const auto wave = (at < 0.5 ? 1.0 : -1.0) + blep(at, step) - blep(otherEdge, step);
                    signal += voices[voice] * static_cast<float>(wave);
                    at += step;
                    at -= std::floor(at);
                }
            const auto output = level * follow(tone, signal * outputEnvelope, colour);
            left[frame] = right[frame] = output;
        }
    }

private:
    static float pole(double hz, double rate)
    {
        return static_cast<float>(-std::expm1(-juce::MathConstants<double>::twoPi * std::min(hz, 0.45 * rate) / rate));
    }
    static float follow(float& memory, float sample, float step) { return memory += (sample - memory) * step; }

    // Smooth both pulse edges so the octave-up voice does not fold high harmonics back into the note.
    static double blep(double phase, double step)
    {
        if (phase < step)
        {
            const auto t = phase / step;
            return 2 * t - t * t - 1;
        }
        if (phase > 1 - step)
        {
            const auto t = (phase - 1) / step;
            return t * t + 2 * t + 1;
        }
        return 0;
    }

    std::array<double, 4> phase {};
    double target = 0, increment = 0;
    float detectorLow = 0, detectorDc = 0, envelope = 0, outputEnvelope = 0, tone = 0;
    int sinceEdge = 0, previousPeriod = 0;
    bool armed = false;
};
}
