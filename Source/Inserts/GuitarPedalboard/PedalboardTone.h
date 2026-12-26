#pragma once

#include "PedalboardExtras.h"

namespace studio
{
class GraphicEqualizer
{
public:
    void reset()
    {
        gains.fill(std::numeric_limits<float>::quiet_NaN());
        for (auto& band : filters)
            for (auto& side : band) side.reset();
    }

    void process(juce::AudioBuffer<float>& audio, const std::array<float, 8>& values, double rate)
    {
        for (size_t i = 0; i < filters.size(); ++i)
        {
            if (gains[i] != values[i])
            {
                const auto frequency = std::min(100.0 * (1 << i), rate * 0.45);
                const auto coefficients = juce::IIRCoefficients::makePeakFilter(rate, frequency, 1.41,
                    juce::Decibels::decibelsToGain(static_cast<double>(values[i])));
                for (auto& side : filters[i]) side.setCoefficients(coefficients);
                gains[i] = values[i];
            }
            for (int ch = 0; ch < 2; ++ch)
                filters[i][ch].processSamples(audio.getWritePointer(ch), audio.getNumSamples());
        }
        audio.applyGain(juce::Decibels::decibelsToGain(values[7]));
    }

private:
    std::array<float, 7> gains {};
    std::array<std::array<juce::SingleThreadedIIRFilter, 2>, 7> filters;
};

class TriChorus
{
public:
    void prepare(double sampleRate)
    {
        rate = sampleRate;
        for (auto& line : lines) line.resize(static_cast<size_t>(std::ceil(rate * 0.048)) + 2);
        reset();
    }

    void reset()
    {
        for (auto& line : lines) std::fill(line.begin(), line.end(), 0.0f);
        cursor = 0;
        phase = 0;
    }

    void process(juce::AudioBuffer<float>& audio, const PedalboardExtras::Values& v)
    {
        const auto size = static_cast<int>(lines.front().size());
        const double depth = v[1] * 0.000055, spread = v[2] * 0.0025;
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& line = lines[ch];
                const auto dry = audio.getSample(ch, i);
                line[cursor] = dry;
                float wet = 0;
                for (int voice = 0; voice < 3; ++voice)
                {
                    const auto angle = juce::MathConstants<double>::twoPi * (phase + voice / 3.0 + ch * spread);
                    const auto lag = rate * (0.012 + 0.006 * voice + depth * std::sin(angle));
                    auto pos = cursor - lag;
                    if (pos < 0) pos += size;
                    const auto first = static_cast<int>(pos);
                    wet += std::lerp(line[first], line[first + 1 == size ? 0 : first + 1], static_cast<float>(pos - first));
                }
                audio.setSample(ch, i, std::lerp(dry, wet / 3, v[3] * 0.01f));
            }
            phase += v[0] / rate;
            if (phase >= 1) phase -= 1;
            if (++cursor == size) cursor = 0;
        }
    }

private:
    std::array<std::vector<float>, 2> lines;
    int cursor = 0;
    double phase = 0, rate = 48000;
};
}
