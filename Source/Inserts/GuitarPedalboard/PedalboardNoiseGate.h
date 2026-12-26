#pragma once

#include "../../Shared/Dsp/DynamicsDSP.h"
#include "PedalboardExtras.h"
#include <span>

namespace studio
{
class PedalboardNoiseGate
{
public:
    using Values = PedalboardExtras::Values;

    void tailguard(juce::AudioBuffer<float>& audio, const Values& v, double rate)
    {
        const auto openAt = juce::Decibels::decibelsToGain(v[0]);
        const auto closeAt = openAt * 0.72f;
        const auto floor = juce::Decibels::decibelsToGain(v[1]);
        const auto detectorRelease = DynamicsProcessorState::coefficient(6, rate);
        const auto attack = DynamicsProcessorState::coefficient(0.55f, rate);
        const auto quick = DynamicsProcessorState::coefficient(v[2] * 0.15f, rate);
        const auto slow = DynamicsProcessorState::coefficient(v[2], rate);
        const auto fullSustain = static_cast<int>(0.24 * rate);
        apply(audio, {}, [&](float peak) {
            envelope = std::max(peak, detectorRelease * envelope);
            if (envelope >= (opened ? closeAt : openAt))
            {
                if (!opened) openFrames = 0;
                opened = true;
                openFrames = std::min(openFrames + 1, fullSustain);
            }
            else opened = false;
            const auto sustain = v[3] == 0 ? static_cast<float>(openFrames) / static_cast<float>(fullSustain) : 0.0f;
            return follow(floor, attack, std::lerp(quick, slow, sustain));
        });
    }

    void clearpath(juce::AudioBuffer<float>& audio, std::span<const float> clean, const Values& v, double rate)
    {
        const auto openAt = juce::Decibels::decibelsToGain(v[0]);
        const auto closeAt = openAt * 0.63f;
        const auto hold = juce::roundToInt(rate * v[1] * 0.001);
        const auto floor = v[5] == 0 ? juce::Decibels::decibelsToGain(v[3]) : 0.0f;
        const auto attack = DynamicsProcessorState::coefficient(0.65f, rate);
        const auto release = DynamicsProcessorState::coefficient(v[2], rate);
        apply(audio, v[4] == 0 ? clean : std::span<const float>{}, [&](float peak) {
            if (peak >= (opened ? closeAt : openAt))
            {
                opened = true;
                holdFrames = hold;
            }
            else if (holdFrames > 0) --holdFrames;
            else opened = false;
            return follow(floor, attack, release);
        });
    }

private:
    template <typename Detector>
    static void apply(juce::AudioBuffer<float>& audio, std::span<const float> key, Detector&& detect)
    {
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto peak = key.empty() ? std::max(std::abs(left[i]), std::abs(right[i])) : key[static_cast<size_t>(i)];
            const auto attenuation = detect(peak);
            left[i] *= attenuation;
            right[i] *= attenuation;
        }
    }

    float follow(float floor, float attack, float release)
    {
        const auto target = opened ? 1.0f : floor;
        gain = target + (opened ? attack : release) * (gain - target);
        if (std::abs(gain - target) < 0.00001f) gain = target;
        return gain;
    }

    float envelope = 0, gain = 0;
    int openFrames = 0, holdFrames = 0;
    bool opened = false;
};
}
