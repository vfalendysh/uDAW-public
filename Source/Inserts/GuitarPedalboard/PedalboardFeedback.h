#pragma once

#include "PedalboardExtras.h"

namespace studio
{
// The two delay taps crossfade while their read speed changes the pitch.
// Feeding the shifted output back into the input transposes each repeat again.
class PitchEcho
{
public:
    void prepare(double sampleRate)
    {
        rate = sampleRate;
        for (auto& line : history) line.resize(static_cast<size_t>(std::ceil(rate * 0.72)) + 4);
        reset();
    }

    void reset()
    {
        for (auto& line : history) std::fill(line.begin(), line.end(), 0.0f);
        at = 0;
        phase = 0;
        tone = {};
    }

    void process(juce::AudioBuffer<float>& audio, const PedalboardExtras::Values& v)
    {
        const auto mix = v[0] * 0.01f, feedback = v[2] * 0.01f;
        const double grain = rate * 0.048, delay = rate * v[3] * 0.001;
        const auto step = (std::exp2(v[1] / 12.0) - 1) / grain;
        const float pole = static_cast<float>(-std::expm1(-2 * juce::MathConstants<double>::pi * v[4] / rate));
        const int size = static_cast<int>(history.front().size());
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const double other = phase < 0.5 ? phase + 0.5 : phase - 0.5;
            const float blend = static_cast<float>(0.5 - 0.5 * std::cos(juce::MathConstants<double>::twoPi * phase));
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& line = history[ch];
                const auto tap = [&](double head) {
                    double pos = at - delay - grain * (1 - head);
                    if (pos < 0) pos += size;
                    const auto first = static_cast<int>(pos);
                    return std::lerp(line[first], line[first + 1 == size ? 0 : first + 1], static_cast<float>(pos - first));
                };
                const float wet = std::lerp(tap(other), tap(phase), blend);
                const float input = audio.getSample(ch, i);
                tone[ch] += pole * (wet - tone[ch]);
                line[at] = std::tanh(input + feedback * tone[ch]);
                audio.setSample(ch, i, std::lerp(input, wet, mix));
            }
            phase += step;
            phase -= std::floor(phase);
            if (++at == size) at = 0;
        }
    }

private:
    double rate = 48000, phase = 0;
    int at = 0;
    std::array<std::vector<float>, 2> history;
    std::array<float, 2> tone {};
};

// Delayed, inverting feedback around a biased clipping stage. Increasing the
// loop gain past unity produces oscillation even after the string has decayed.
class BiasFuzz
{
public:
    void prepare(double sampleRate)
    {
        rate = sampleRate;
        for (auto& line : history) line.resize(static_cast<size_t>(std::ceil(rate * 0.01)) + 2);
        reset();
    }

    void reset()
    {
        for (auto& line : history) std::fill(line.begin(), line.end(), 0.0f);
        at = 0;
        envelope = {};
        dc = {};
    }

    void process(juce::AudioBuffer<float>& audio, const PedalboardExtras::Values& v)
    {
        const float drive = juce::Decibels::decibelsToGain(v[0]);
        const float bias = v[1] * 0.012f, offset = std::tanh(bias);
        const float gate = v[2] * 0.001f, instability = 1 - v[3] * 0.01f;
        const float feedback = 2.15f * instability * (1 - 0.6f * gate * 10);
        const float level = juce::Decibels::decibelsToGain(v[4]);
        const auto delay = std::max(1, juce::roundToInt(rate * (0.0003 + 0.003 * instability + 0.0008 * std::abs(bias))));
        const auto size = static_cast<int>(history.front().size());
        const auto release = static_cast<float>(std::exp(-1.0 / (rate * 0.017)));
        const auto dcPole = static_cast<float>(-std::expm1(-2 * juce::MathConstants<double>::pi * 15 / rate));
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto read = (at - delay + size) % size;
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& line = history[ch];
                const float input = audio.getSample(ch, i);
                envelope[ch] = std::max(std::abs(input), envelope[ch] * release);
                const float open = gate > 0 ? std::clamp((envelope[ch] - gate) * 4 / gate, 0.0f, 1.0f) : 1.0f;
                const float seed = instability > 0.55f ? 0.00001f : 0.0f;
                const float wet = open * (std::tanh(input * drive + bias - feedback * line[read] + seed) - offset);
                line[at] = wet;
                dc[ch] += dcPole * (wet - dc[ch]);
                audio.setSample(ch, i, level * (wet - dc[ch]));
            }
            if (++at == size) at = 0;
        }
    }

private:
    std::array<std::vector<float>, 2> history;
    std::array<float, 2> envelope {}, dc {};
    int at = 0;
    double rate = 48000;
};
}
