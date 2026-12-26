#include "MotionEngine.h"
#include <complex>

namespace studio
{
namespace
{
float cutoffFor(float position, float rate)
{
    const auto top = std::min(18000.f, rate * .42f);
    const auto travel = position < 0 ? 1.f + position : position;
    return 25.f * std::pow(top / 25.f, travel);
}

float level(float* const* data, int channels, int i)
{
    float peak = 0;
    for (int channel = 0; channel < channels; ++channel)
        peak = std::max(peak, std::abs(data[channel][i]));
    return peak;
}
}

void MotionEngine::prepare(double sampleRate)
{
    rate = static_cast<float>(sampleRate);
    meterRate.store(rate, std::memory_order_relaxed);
    smoothing = -std::expm1(-1.f / (.004f * rate));
    reset();
}

void MotionEngine::reset()
{
    lowPass = {};
    highPass = {};
    inputFollower = keyFollower = position = 0;
    starting = true;
    phase = 0;
    meterPosition.store(0, std::memory_order_relaxed);
}

// Topology-preserving state-variable filter. Both sides remain warm through zero.
float MotionEngine::Filter::tick(float x, float g, float damping, bool highpass)
{
    const auto high = (x - (g + damping) * first - second) / (1.f + g * (g + damping));
    const auto band = g * high + first;
    const auto low = g * band + second;
    first = 2.f * band - first;
    second = 2.f * low - second;
    return highpass ? high : low;
}

float MotionEngine::blend(float position)
{
    const auto x = std::min(1.f, std::abs(position) * 8);
    return x * x * (3.f - 2.f * x);
}

void MotionEngine::process(juce::AudioBuffer<float>& audio, int channels, int keys, const Controls& controls,
                           juce::Optional<double> ppq, bool bypass)
{
    const juce::ScopedNoDenormals noDenormals;
    if (ppq) phase = *ppq / controls.beats;
    phase -= std::floor(phase);
    const auto step = controls.bpm / (60. * rate * controls.beats);
    const auto attack = -std::expm1(-1000.f / (rate * controls.attack));
    const auto release = -std::expm1(-1000.f / (rate * controls.release));
    const auto gain = juce::Decibels::decibelsToGain(controls.sensitivity);
    const auto follow = [&](float& envelope, float peak) {
        const auto target = std::clamp(peak * gain, 0.f, 1.f);
        envelope += (target - envelope) * (target > envelope ? attack : release);
        if (envelope < .00001f) envelope = 0;
    };
    const auto smooth = [&](float& current, float target) {
        if (starting || std::abs(target - current) < .0001f) current = target;
        else current += (target - current) * smoothing;
    };
    const auto warp = juce::MathConstants<float>::pi / rate;
    const auto openLow = std::tan(warp * std::min(18000.f, rate * .42f));
    const auto openHigh = std::tan(warp * cutoffFor(0, rate));
    auto* const* data = audio.getArrayOfWritePointers();
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        follow(inputFollower, level(data, channels, i));
        follow(keyFollower, level(data + channels, keys, i));
        float motion = 0;
        switch (controls.source)
        {
            case tempo: motion = static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * phase)); break;
            case input: motion = inputFollower; break;
            case sidechain: motion = keyFollower; break;
            default: break;
        }
        phase += step;
        if (phase >= 1) --phase;

        // Smooth the combined control so source, tempo and automation changes share one transition.
        smooth(position, std::clamp((controls.sweep + controls.depth * motion) * .01f, -1.f, 1.f));
        smooth(q, controls.resonance);
        smooth(mix, controls.mix * .01f);
        starting = false;
        const auto damping = 1.f / q;
        const auto amount = blend(position) * mix;
        const auto g = std::tan(warp * cutoffFor(position, rate));
        for (int channel = 0; channel < channels; ++channel)
        {
            auto& sample = data[channel][i];
            if (!std::isfinite(sample)) sample = 0;
            const auto low = lowPass[channel].tick(sample, position < 0 ? g : openLow, damping, false);
            const auto high = highPass[channel].tick(sample, position > 0 ? g : openHigh, damping, true);
            if (!bypass && amount > 0)
                sample += amount * ((position < 0 ? low : high) - sample);
        }
    }
    meterPosition.store(position, std::memory_order_relaxed);
    meterMix.store(mix, std::memory_order_relaxed);
    meterQ.store(q, std::memory_order_relaxed);
    hasKey.store(keys > 0, std::memory_order_relaxed);
}

MotionEngine::Response MotionEngine::response() const
{
    const auto sweep = meterPosition.load(std::memory_order_relaxed);
    const auto sampleRate = meterRate.load(std::memory_order_relaxed);
    return {sweep, cutoffFor(sweep, sampleRate), blend(sweep) * meterMix.load(std::memory_order_relaxed),
            meterQ.load(std::memory_order_relaxed), sampleRate};
}

MotionEngine::Response MotionEngine::manualResponse(float sweep, float resonance, float amount) const
{
    const auto sampleRate = meterRate.load(std::memory_order_relaxed);
    return {sweep, cutoffFor(sweep, sampleRate), blend(sweep) * amount, resonance, sampleRate};
}

float MotionEngine::Response::magnitude(float hz) const
{
    const auto warp = juce::MathConstants<float>::pi / rate;
    const auto r = std::tan(warp * std::min(hz, rate * .499f)) / std::tan(warp * cutoff);
    const auto numerator = sweep < 0 ? 1.f : -r * r;
    const auto filtered = numerator / std::complex<float>(1.f - r * r, r / q);
    return std::abs((1.f - mix) + mix * filtered);
}
}
