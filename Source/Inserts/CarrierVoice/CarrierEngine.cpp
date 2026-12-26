#include "CarrierEngine.h"

namespace studio
{
namespace
{
constexpr float damping = .30f;

float saw(float phase, float delta)
{
    // Correct the discontinuity at the saw wrap.
    float value = 2 * phase - 1;
    if (phase < delta)
    {
        const auto edge = phase / delta;
        value -= 2 * edge - edge * edge - 1;
    }
    else if (phase > 1 - delta)
    {
        const auto edge = (phase - 1) / delta;
        value -= edge * edge + 2 * edge + 1;
    }
    return value;
}

float read(float sample)
{
    return std::isfinite(sample) ? std::clamp(sample, -16.f, 16.f) : 0.f;
}
}

void CarrierEngine::Band::tune(float g)
{
    a = 1.f / (1.f + g * (g + damping));
    b = g * a;
    c = g * b;
}

float CarrierEngine::Band::tick(Filter& state, float sample) const
{
    const auto delta = sample - state.z2;
    const auto band = a * state.z1 + b * delta;
    const auto low = state.z2 + b * state.z1 + c * delta;
    state.z1 = 2 * band - state.z1;
    state.z2 = 2 * low - state.z2;
    return damping * band;
}

float CarrierEngine::Gate::update(float peak, int fadeStart, int fadeLength)
{
    silentSamples = peak > .000001f ? 0 : std::min(fadeStart + fadeLength, silentSamples + 1);
    return 1.f - static_cast<float>(std::max(0, silentSamples - fadeStart)) / fadeLength;
}

void CarrierEngine::prepare(double sampleRate)
{
    rate = static_cast<float>(sampleRate);
    for (int i = 0; i < count; ++i)
    {
        const auto hz = std::min(rate * .43f, 110.f * std::pow(75.f, i / static_cast<float>(count - 1)));
        bands[i].tune(std::tan(juce::MathConstants<float>::pi * hz / rate));
    }
    for (auto& weight : weights) weight.reset(rate, .012);
    for (auto* ramp : {&pitch, &drive, &shift, &mix, &gain}) ramp->reset(rate, .015);
    hold = std::max(1, juce::roundToInt(rate * .025f));
    fade = std::max(1, juce::roundToInt(rate * .010f));
    meterDecay = std::exp(-1.f / (rate * .095f));
    reset();
}

void CarrierEngine::reset()
{
    for (auto& band : bands)
    {
        band.analysis = {};
        band.synthesis = {};
        band.envelope = {};
        band.level = 0;
    }
    for (auto& value : meter.analysis) value.store(0, std::memory_order_relaxed);
    for (auto& value : meter.synthesis) value.store(0, std::memory_order_relaxed);
    voiceGate = keyGate = {};
    phase = 0;
    seed = 1;
    starting = true;
}

void CarrierEngine::process(juce::AudioBuffer<float>& audio, int channels, int keys, const Controls& controls,
                            bool bypass)
{
    const juce::ScopedNoDenormals noDenormals;
    const auto set = [this](auto& value, float target) {
        if (starting) value.setCurrentAndTargetValue(target);
        else value.setTargetValue(target);
    };
    for (int i = 0; i < 4; ++i) set(weights[i], i == controls.source ? 1.f : 0.f);
    set(pitch, controls.pitch);
    set(drive, juce::Decibels::decibelsToGain(controls.drive));
    set(shift, controls.shift);
    set(mix, controls.mix * .01f);
    set(gain, juce::Decibels::decibelsToGain(controls.output));
    starting = false;

    const auto attack = -std::expm1(-1000.f / (controls.attack * rate));
    const auto release = -std::expm1(-1000.f / (controls.release * rate));
    std::array<float, count> tilt {};
    for (int i = 0; i < count; ++i)
        tilt[i] = juce::Decibels::decibelsToGain(controls.tilt * (2.f * i / (count - 1) - 1.f));
    auto* const* data = audio.getArrayOfWritePointers();
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        std::array<float, 2> voice {}, key {}, carrier {};
        for (int ch = 0; ch < channels; ++ch)
        {
            voice[ch] = read(data[ch][i]);
            if (keys > 0) key[ch] = read(data[channels + std::min(ch, keys - 1)][i]);
        }
        if (keys == 2 && channels == 1)
            key[0] = .5f * (key[0] + read(data[channels + 1][i]));

        const auto inputGain = drive.getNextValue();
        const auto step = pitch.getNextValue() / rate;
        const auto tone = saw(phase, step);
        phase += step;
        if (phase >= 1) phase -= 1;
        seed = seed * 1664525u + 1013904223u;
        const auto air = static_cast<float>(seed >> 8) / 8388608.f - 1.f;
        const auto own = weights[self].getNextValue();
        const auto oscillator = weights[synth].getNextValue() * tone + weights[noise].getNextValue() * air;
        const auto aux = weights[external].getNextValue();
        const auto voiceOpen = voiceGate.update(std::max(std::abs(voice[0]), std::abs(voice[1])), hold, fade);
        const auto keyOpen = keyGate.update(std::max(std::abs(key[0]), std::abs(key[1])), 0, fade);
        const auto gate = voiceOpen * (1.f - aux * (1.f - keyOpen));
        for (int ch = 0; ch < channels; ++ch)
            carrier[ch] = own * std::tanh(4.f * voice[ch]) + oscillator + aux * key[ch];

        for (auto& band : bands)
        {
            band.level *= meterDecay;
            for (int ch = 0; ch < channels; ++ch)
            {
                const auto level = std::abs(band.tick(band.analysis[ch], voice[ch]));
                auto& envelope = band.envelope[ch];
                envelope += (level - envelope) * (level > envelope ? attack : release);
                if (voiceOpen == 0) envelope = 0;
            }
        }

        // Translate the analysis envelopes across logarithmic bands without retuning the filters.
        const auto offset = shift.getNextValue();
        std::array<float, 2> sum {};
        for (int j = 0; j < count; ++j)
        {
            auto& band = bands[j];
            const auto origin = std::clamp(j - offset, 0.f, static_cast<float>(count - 1));
            const auto first = static_cast<int>(origin);
            const auto next = std::min(first + 1, count - 1);
            for (int ch = 0; ch < channels; ++ch)
            {
                const auto envelope = std::lerp(bands[first].envelope[ch], bands[next].envelope[ch], origin - first);
                const auto wet = band.tick(band.synthesis[ch], carrier[ch]) * envelope * tilt[j];
                sum[ch] += wet;
                band.level = std::max(band.level, std::abs(wet) * gate);
            }
        }
        const auto amount = mix.getNextValue();
        const auto trim = gain.getNextValue();
        if (!bypass)
            for (int ch = 0; ch < channels; ++ch)
                data[ch][i] = std::lerp(voice[ch], gate * std::tanh(inputGain * 6.f * sum[ch]), amount) * trim;
    }
    meter.connected.store(keys > 0, std::memory_order_relaxed);
    for (int i = 0; i < count; ++i)
    {
        const auto& band = bands[i];
        meter.analysis[i].store(std::max(band.envelope[0], band.envelope[1]), std::memory_order_relaxed);
        meter.synthesis[i].store(band.level, std::memory_order_relaxed);
    }
}
}
