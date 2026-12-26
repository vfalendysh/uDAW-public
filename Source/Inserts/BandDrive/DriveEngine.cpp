#include "DriveEngine.h"

namespace studio
{
namespace
{
float shape(int circuit, float x)
{
    switch (circuit)
    {
        case DriveEngine::round: return std::tanh(x);
        case DriveEngine::soft: return x / (1.f + std::abs(x));
        case DriveEngine::clip: return std::clamp(x, -1.f, 1.f);
        case DriveEngine::fold: return std::sin(x);
        default: return x;
    }
}
}

void DriveEngine::prepare(double rate)
{
    crossover.prepare(rate);
    decay = static_cast<float>(std::exp(-1. / (.18 * rate)));
    for (auto& lane : lanes)
    {
        lane.gain.reset(rate, .015);
        for (auto& weight : lane.weights) weight.reset(rate, .015);
    }
    for (auto* ramp : {&mix, &output, &topology}) ramp->reset(rate, .015);
    reset();
}

void DriveEngine::reset()
{
    crossover.reset();
    for (auto& lane : lanes)
    {
        lane.previous = lane.previousDelta = {};
        lane.peak = 0;
    }
    for (auto& peak : peaks) peak.store(0, std::memory_order_relaxed);
    dry = {};
    count = settling = 0;
}

void DriveEngine::process(juce::AudioBuffer<float>& audio, const Controls& controls, bool bypass)
{
    const juce::ScopedNoDenormals guard;
    const auto set = [this](Ramp& ramp, float value) {
        if (count == 0) ramp.setCurrentAndTargetValue(value);
        else ramp.setTargetValue(value);
    };
    set(mix, controls.mix * .01f);
    set(output, juce::Decibels::decibelsToGain(controls.output));
    for (int i = 0; i < Split::capacity; ++i)
    {
        auto& lane = lanes[i];
        set(lane.gain, juce::Decibels::decibelsToGain(controls.drive[i]));
        for (int k = 0; k < modes; ++k) set(lane.weights[k], controls.circuit[i] == k ? 1.f : 0.f);
    }
    if (!count)
    {
        count = controls.count;
        topology.setCurrentAndTargetValue(1);
    }
    crossover.configure(count, controls.cutoffs);
    topology.setTargetValue(count == controls.count && settling == 0 ? 1.f : 0.f);
    auto* left = audio.getWritePointer(0);
    auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        // Redivide the top band only while the nonlinear component is faded out.
        if (count != controls.count && !topology.isSmoothing())
        {
            count = controls.count;
            crossover.configure(count, controls.cutoffs);
            settling = Split::latency;
        }
        if (settling > 0 && --settling == 0 && count == controls.count) topology.setTargetValue(1);
        const auto frame = crossover.process(left[i], right ? right[i] : left[i]);
        Split::Stereo delta {};
        for (int j = 0; j < Split::capacity; ++j)
        {
            auto& lane = lanes[j];
            const auto gain = lane.gain.getNextValue();
            const auto trim = 1.f / std::sqrt(gain);
            std::array<float, modes> weights {};
            for (int k = 0; k < modes; ++k) weights[k] = lane.weights[k].getNextValue();
            lane.peak *= decay;
            if (j >= count) continue;
            const auto change = [&](float x) {
                float result = 0;
                for (int k = 1; k < modes; ++k)
                    if (weights[k] != 0) result += weights[k] * (shape(k, x * gain) * trim - x);
                return result;
            };
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto x = frame[j][ch];
                const auto prior = lane.previous[ch];
                // Evaluate the nonlinear difference at 2x and decimate with a
                // symmetric three-tap low-pass centred on the previous sample.
                const auto midpoint = change(.5f * (x + prior));
                const auto altered = .5f * change(prior) + .25f * (midpoint + lane.previousDelta[ch]);
                delta[ch] += altered;
                lane.peak = std::max(lane.peak, std::abs(prior + altered));
                lane.previousDelta[ch] = midpoint;
                lane.previous[ch] = x;
            }
        }
        const auto amount = mix.getNextValue() * topology.getNextValue();
        const auto trim = output.getNextValue();
        left[i] = bypass ? dry[0] : (dry[0] + amount * delta[0]) * trim;
        if (right) right[i] = bypass ? dry[1] : (dry[1] + amount * delta[1]) * trim;
        dry = crossover.dry();
    }
    for (int j = 0; j < Split::capacity; ++j)
        peaks[j].store(lanes[j].peak, std::memory_order_relaxed);
}
}
