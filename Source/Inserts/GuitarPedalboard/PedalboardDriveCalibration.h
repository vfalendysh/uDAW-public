#pragma once

#include "PedalboardExtras.h"
#include <juce_dsp/juce_dsp.h>

namespace studio
{
class PedalboardDriveCalibration
{
public:
    void prepare(double sampleRate, bool useMeasuredVoicings)
    {
        enabled = useMeasuredVoicings;
        if (enabled)
            for (size_t i = 0; i < profiles.size(); ++i)
                filters[i] = makeFilter(sampleRate, profiles[i]);
        reset();
    }

    void reset()
    {
        if (current == profiles.size()) return;
        current = profiles.size();
        history = {};
    }

    template<typename Render>
    void process(PedalType type, juce::AudioBuffer<float>& audio, Render render)
    {
        const auto index = find(type);
        if (index == profiles.size())
        {
            render();
            return;
        }

        if (current != index)
        {
            history = {};
            current = index;
        }
        const auto& filter = filters[index];
        audio.applyGain(filter.input);
        render();

        const juce::ScopedNoDenormals noDenormals;
        for (size_t channel = 0; channel < history.size(); ++channel)
        {
            auto* samples = audio.getWritePointer(static_cast<int>(channel));
            auto& memory = history[channel];
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                auto sample = samples[i];
                for (size_t band = 0; band < filter.sections.size(); ++band)
                {
                    const auto& c = filter.sections[band];
                    auto& z = memory[band];
                    const auto output = c[0] * sample + z[0];
                    z[0] = c[1] * sample - c[3] * output + z[1];
                    z[1] = c[2] * sample - c[4] * output;
                    sample = output;
                }
                samples[i] = sample * filter.output;
            }
        }
    }

private:
    struct Profile
    {
        PedalType type;
        float input, bass, mid, treble, output;
    };

    // Measured from representative pedal-only captures. Each drive keeps its own clipping and controls.
    static constexpr std::array profiles {
        Profile{PedalType::hardClip, 11.9f, -4.3f, 3.4f, 7.5f, -2.7f},
        Profile{PedalType::goldDrive, -0.9f, 6.3f, 2.8f, -14.0f, -1.7f},
        Profile{PedalType::midDrive, 11.9f, 2.5f, 0.3f, 2.0f, -10.5f},
        Profile{PedalType::chainsaw, 11.9f, -1.9f, 14.0f, -2.2f, -8.7f},
        Profile{PedalType::super, -3.9f, -8.6f, 3.1f, 3.1f, 1.7f},
        Profile{PedalType::blendDrive, 11.9f, -5.4f, -2.2f, -9.5f, 0.5f},
    };

    struct Filter
    {
        std::array<std::array<float, 5>, 3> sections {};
        float input = 1, output = 1;
    };

    size_t find(PedalType type) const
    {
        if (enabled)
            for (size_t i = 0; i < profiles.size(); ++i)
                if (profiles[i].type == type) return i;
        return profiles.size();
    }

    static Filter makeFilter(double rate, const Profile& profile)
    {
        using Coefficients = juce::dsp::IIR::ArrayCoefficients<double>;
        const auto hz = [rate](double cutoff) { return std::min(cutoff, rate * 0.45); };
        const auto gain = [](float db) { return juce::Decibels::decibelsToGain(static_cast<double>(db)); };
        const std::array coefficients {
            Coefficients::makeLowShelf(rate, hz(250), 0.70710678, gain(profile.bass)),
            Coefficients::makePeakFilter(rate, hz(890), 0.85, gain(profile.mid)),
            Coefficients::makeHighShelf(rate, hz(2700), 0.70710678, gain(profile.treble))
        };
        Filter filter;
        for (size_t i = 0; i < coefficients.size(); ++i)
        {
            const auto& c = coefficients[i];
            filter.sections[i] = {static_cast<float>(c[0] / c[3]), static_cast<float>(c[1] / c[3]),
                static_cast<float>(c[2] / c[3]), static_cast<float>(c[4] / c[3]), static_cast<float>(c[5] / c[3])};
        }
        filter.input = static_cast<float>(gain(profile.input));
        filter.output = static_cast<float>(gain(profile.output));
        return filter;
    }

    std::array<Filter, profiles.size()> filters {};
    std::array<std::array<std::array<float, 2>, 3>, 2> history {};
    size_t current = profiles.size();
    bool enabled = false;
};
}
