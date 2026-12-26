#include "FrequencyShift.h"

namespace studio
{
FrequencyShift::FrequencyShift()
{
    shift = amount("shift", "Shift", -1000, 1000, 1, 50, "Hz");
    fine = amount("fine", "Fine", -10, 10, .01f, 0, "Hz");
    mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
}

void FrequencyShift::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.frequency-shift", "Frequency Shift", 458);
}

bool FrequencyShift::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto input = layout.getMainInputChannelSet();
    return input == layout.getMainOutputChannelSet() &&
           (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo());
}

float FrequencyShift::offset(const EffectControlValues& controls) const
{
    return controls.get(shift) + controls.get(fine);
}

void FrequencyShift::prepareToPlay(double sampleRate, int)
{
    rate = sampleRate;
    delay = 2 * std::clamp(juce::roundToInt(rate * .005), 1, 1024);
    setLatencySamples(delay);
    // A Blackman-windowed Hilbert transform has odd symmetry. Even taps
    // vanish, so only the positive odd offsets need coefficients.
    coefficients.resize(static_cast<size_t>(delay / 2));
    constexpr auto pi = juce::MathConstants<double>::pi;
    for (int k = 1; k < delay; k += 2)
    {
        const double angle = pi * k / delay;
        const double window = .42 + .5 * std::cos(angle) + .08 * std::cos(2 * angle);
        coefficients[static_cast<size_t>(k / 2)] = static_cast<float>(2 * window / (pi * k));
    }
    for (auto& channel : history) channel.resize(static_cast<size_t>(4 * delay));
    frequency.reset(rate, .015);
    blend.reset(rate, .015);
    reset();
}

void FrequencyShift::reset()
{
    for (auto& channel : history) std::fill(channel.begin(), channel.end(), 0.f);
    phase = 0;
    cursor = 0;
    firstBlock = true;
}

void FrequencyShift::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, false);
}

void FrequencyShift::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, true);
}

void FrequencyShift::render(juce::AudioBuffer<float>& audio, bool bypass)
{
    if (delay == 0 || audio.getNumSamples() == 0) return;
    const juce::ScopedNoDenormals noDenormals;
    const auto controls = audition.playback(*this);
    const float hz = offset(controls);
    // At zero offset, fade back to the delayed original so automation
    // cannot leave the signal at an arbitrary phase rotation.
    const float wet = hz == 0.f ? 0.f : controls.get(mix) * .01f;
    if (firstBlock)
    {
        frequency.setCurrentAndTargetValue(hz);
        blend.setCurrentAndTargetValue(wet);
        firstBlock = false;
    }
    else
    {
        frequency.setTargetValue(hz);
        blend.setTargetValue(wet);
    }

    const auto channels = std::min(2, audio.getNumChannels());
    const auto samples = audio.getArrayOfWritePointers();
    constexpr auto tau = juce::MathConstants<double>::twoPi;
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        const float amount = blend.getNextValue();
        const bool active = !bypass && amount > 0;
        const float cosine = active ? static_cast<float>(std::cos(phase)) : 0.f;
        const float sine = active ? static_cast<float>(std::sin(phase)) : 0.f;
        for (int channel = 0; channel < channels; ++channel)
        {
            // Mirroring the delay line makes the symmetric reads contiguous
            // across the wrap. Keep the dry path and bypass sample aligned.
            auto* start = history[static_cast<size_t>(channel)].data() + cursor;
            start[0] = start[2 * delay] = samples[channel][i];
            const auto* centre = start + delay;
            const float dry = *centre;
            float output = dry;
            if (active)
            {
                float quadrature = 0;
                for (int k = 1; k < delay; k += 2)
                    quadrature += coefficients[static_cast<size_t>(k / 2)] * (centre[-k] - centre[k]);
                output = std::lerp(dry, dry * cosine - quadrature * sine, amount);
            }
            samples[channel][i] = output;
        }
        if (++cursor == 2 * delay) cursor = 0;
        phase += frequency.getNextValue() * tau / rate;
        if (phase >= tau) phase -= tau;
        if (phase < 0) phase += tau;
    }
}
}
