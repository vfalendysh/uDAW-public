#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>

namespace studio::soundscapeDsp
{

class Oscillator
{
public:
    static void prepare() { (void) table(); }

    static float sine(float position)
    {
        position -= std::floor(position);
        const auto sample = position * static_cast<float>(tableSize);
        const auto index = std::min(static_cast<size_t>(sample), tableSize - 1);
        return std::lerp(table()[index], table()[index + 1], sample - static_cast<float>(index));
    }

    float tick(float cycles)
    {
        const auto sample = sine(phase);
        phase += std::clamp(cycles, 0.f, .45f);
        if (phase >= 1.f) phase -= 1.f;
        return sample;
    }

    float phase = 0.f;

private:
    static constexpr size_t tableSize = 2048;
    static const std::array<float, tableSize + 1>& table()
    {
        static const auto values = [] {
            std::array<float, tableSize + 1> result {};
            for (size_t i = 0; i < tableSize; ++i)
                result[i] = std::sin(juce::MathConstants<float>::twoPi * static_cast<float>(i) / tableSize);
            return result;
        }();
        return values;
    }
};

struct Band
{
    void prepare(float lowHz, float highHz, float inverseRate)
    {
        const auto pole = [inverseRate](float hz) {
            const auto cycles = std::min(.43f, hz * inverseRate);
            return -std::expm1(-juce::MathConstants<float>::twoPi * cycles);
        };
        slowCoefficient = pole(lowHz);
        fastCoefficient = pole(highHz);
    }

    void reset() { slow = fast = 0.f; }

    float tick(float sample)
    {
        slow += slowCoefficient * (sample - slow);
        fast += fastCoefficient * (sample - fast);
        return fast - slow;
    }

    float slow = 0.f, fast = 0.f, slowCoefficient = 0.f, fastCoefficient = 0.f;
};

class ModalStrike
{
public:
    void start(float frequency, float strength, float seconds, float inverseRate, const std::array<float, 4>& ratios)
    {
        constexpr std::array weights {.63f, .24f, .12f, .07f};
        for (size_t i = 0; i < partials.size(); ++i)
        {
            const auto cycles = frequency * ratios[i] * inverseRate;
            partials[i] = {{.25f}, cycles, cycles < .44f ? strength * weights[i] : 0.f,
                           std::exp(-inverseRate * (4.f + 2.4f * static_cast<float>(i)) / seconds)};
        }
    }

    float tick()
    {
        float sum = 0.f;
        for (auto& partial : partials)
        {
            if (partial.gain < .00001f) continue;
            sum += partial.oscillator.tick(partial.cycles) * partial.gain;
            partial.gain *= partial.decay;
        }
        return sum;
    }

private:
    struct Partial
    {
        Oscillator oscillator;
        float cycles = 0.f, gain = 0.f, decay = 0.f;
    };
    std::array<Partial, 4> partials {};
};

}
