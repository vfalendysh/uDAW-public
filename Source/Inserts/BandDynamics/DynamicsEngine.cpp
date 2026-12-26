#include "DynamicsEngine.h"
#include "../../Shared/Dsp/DynamicsDSP.h"

namespace studio
{
namespace
{
// A three-decibel knee avoids a sharp slope change at threshold.
float positive(float db)
{
    if (db < -1.5f) return 0;
    if (db > 1.5f) return db;
    return (db + 1.5f) * (db + 1.5f) / 6.f;
}
}

void DynamicsEngine::prepare(double sampleRate)
{
    rate = sampleRate;
    crossover.prepare(rate);
    detector = 1.f - DynamicsProcessorState::coefficient(6, rate);
    for (auto* ramp : {&mix, &output, &floor, &limit}) ramp->reset(rate, .012);
    reset();
}

void DynamicsEngine::reset()
{
    crossover.reset();
    states = {};
    for (auto& value : meters) value.store(0, std::memory_order_relaxed);
    starting = true;
}

void DynamicsEngine::process(juce::AudioBuffer<float>& audio, const Controls& controls, bool bypass)
{
    const juce::ScopedNoDenormals guard;
    crossover.configure(3, {controls.low, controls.high});
    const auto set = [this](auto& ramp, float target) {
        if (starting) ramp.setCurrentAndTargetValue(target);
        else ramp.setTargetValue(target);
    };
    set(mix, controls.mix * .01f);
    set(output, juce::Decibels::decibelsToGain(controls.output));
    set(floor, controls.floor);
    set(limit, controls.limit);
    starting = false;
    std::array<Law, 3> laws {};
    for (int i = 0; i < 3; ++i)
    {
        const auto& band = controls.bands[i];
        laws[i] = {band.threshold, 1.f - 1.f / band.upward, 1.f - 1.f / band.downward,
                   1.f - DynamicsProcessorState::coefficient(band.attack, rate),
                   1.f - DynamicsProcessorState::coefficient(band.release, rate)};
    }

    auto* left = audio.getWritePointer(0);
    auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
    for (int sample = 0; sample < audio.getNumSamples(); ++sample)
    {
        const auto bands = crossover.process(left[sample], right ? right[sample] : left[sample]);
        const auto dry = crossover.dry();
        const auto noiseFloor = floor.getNextValue();
        const auto ceiling = limit.getNextValue();
        Split::Stereo delta {};
        for (int i = 0; i < 3; ++i)
        {
            const auto& law = laws[i];
            auto& state = states[i];
            const auto& signal = bands[i];
            // Stereo-linked RMS detector, independent memory and timing in each band.
            const auto peak = std::max(std::abs(signal[0]), std::abs(signal[1]));
            state.power += (peak * peak - state.power) * detector;
            const auto db = .5f * juce::Decibels::gainToDecibels(std::max(state.power, 0.f), -240.f);
            const auto difference = db - law.threshold;
            const auto boost = std::min(ceiling, law.up * positive(-difference));
            const auto window = std::clamp((db - noiseFloor) * .125f, 0.f, 1.f);
            const auto gate = window * window * (3.f - 2.f * window);
            const auto target = (gate > 0 ? boost : 0.f) - law.down * positive(difference);
            const auto speed = target < state.gainDb ? law.attack : law.release;
            state.gainDb += (target - state.gainDb) * speed;
            if (std::abs(state.gainDb) < .00001f && target == 0) state.gainDb = 0;
            // Never raise a sub-floor signal, including while releasing an earlier boost.
            state.applied = state.gainDb > 0 ? std::min(ceiling, state.gainDb) * gate : state.gainDb;
            const auto offset = juce::Decibels::decibelsToGain(state.applied) - 1.f;
            delta[0] += signal[0] * offset;
            delta[1] += signal[1] * offset;
        }
        const auto trim = output.getNextValue();
        const auto wet = mix.getNextValue();
        left[sample] = bypass ? dry[0] : (dry[0] + wet * delta[0]) * trim;
        if (right) right[sample] = bypass ? dry[1] : (dry[1] + wet * delta[1]) * trim;
    }
    for (int i = 0; i < 3; ++i)
        meters[i].store(bypass ? 0.f : states[i].applied, std::memory_order_relaxed);
}
}
