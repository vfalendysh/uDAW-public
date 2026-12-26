#pragma once

#include "PedalboardExtras.h"

namespace studio
{
class PedalboardClassics
{
public:
    using Values = PedalboardExtras::Values;
    using DelayLine = std::array<std::vector<float>, 2>;
    static constexpr std::array headMasks {1, 2, 4, 3, 5, 6, 7};
    static constexpr std::array headSpacing {1.0, 1.61, 2.37};

    static bool usesDelayLine(PedalType kind)
    {
        return kind == PedalType::tapeHeads || kind == PedalType::bucketEcho ||
               kind == PedalType::filterMatrix || kind == PedalType::deepChorus;
    }
    void prepare(double sampleRate) { rate = sampleRate; reset(); }
    void reset()
    {
        states = {};
        phase = 0;
        for (auto& meter : heads) meter.store(0, std::memory_order_relaxed);
        echoInput.store(0, std::memory_order_relaxed);
    }
    void alignPhase(double cycles) { phase = juce::MathConstants<double>::twoPi * (cycles - std::floor(cycles)); }
    float headLevel(size_t head) const { return heads[head].load(std::memory_order_relaxed); }

    void drive(PedalType kind, juce::AudioBuffer<float>& audio, const Values& values)
    {
        const auto fuzz = kind == PedalType::sustainFuzz;
        const auto mode = static_cast<size_t>(values[3]);
        const auto inputGain = juce::Decibels::decibelsToGain(values[1]);
        const auto level = juce::Decibels::decibelsToGain(values[0]);
        const auto inputPole = pole(fuzz ? std::array{66.0, 43.0, 100.0}[mode] : 235.0);
        const auto tone = values[2] * 0.01f;
        const auto low = pole(455), upper = pole(fuzz ? 1460 : 2700);
        const auto out = pole(fuzz ? std::array{6100.0, 4650.0, 7150.0}[mode] : 4900.0);
        const auto dc = pole(24);
        for (size_t lane = 0; lane < states.size(); ++lane)
        {
            auto* samples = audio.getWritePointer(static_cast<int>(lane));
            auto& state = states[lane];
            for (int frame = 0; frame < audio.getNumSamples(); ++frame)
            {
                const auto x = (samples[frame] - filter(state.input, samples[frame], inputPole)) * inputGain;
                auto signal = std::clamp(x, -0.57f, 0.57f) * 1.35f;
                if (fuzz)
                {
                    const auto stage = std::tanh(x * (mode == 2 ? 1.35f : 0.82f));
                    signal = std::tanh(stage * (mode == 1 ? 2.5f : 3.45f) + 0.055f) - std::tanh(0.055f);
                    signal -= filter(state.dc, signal, dc);
                }
                const auto bass = filter(state.low, signal, low);
                const auto treble = signal - filter(state.high, signal, upper);
                const auto shaped = fuzz ? std::lerp(bass * 1.35f, treble * 1.62f, tone) + 0.28f * signal
                                        : 0.68f * signal + 0.22f * treble;
                samples[frame] = filter(state.out, shaped, out) * level;
            }
        }
    }

    void delay(PedalType kind, juce::AudioBuffer<float>& audio, const Values& values, DelayLine& history, int& cursor, int& ready)
    {
        if (history.front().empty()) return;
        const auto tape = kind == PedalType::tapeHeads;
        const auto bucket = kind == PedalType::bucketEcho;
        const auto matrix = kind == PedalType::filterMatrix;
        const auto mix = values[0] * 0.01f;
        const auto feedback = (tape || bucket || matrix) ? values[1] * 0.01f : 0.0f;
        const auto mask = tape ? headMasks[static_cast<size_t>(values[4])] : 1;
        const auto headsGain = 1.0f / std::sqrt(static_cast<float>(((mask & 1) != 0) + ((mask & 2) != 0) + ((mask & 4) != 0)));
        const auto wear = tape ? values[3] * 0.01f : 0.0f;
        const auto spring = tape && values[5] > 0 ? 0.23f : 0.0f;
        const auto modulation = tape ? 0.00025 + 0.0022 * wear :
            bucket ? values[3] * 0.01 * (values[4] > 0 ? 0.004 : 0.0021) :
            matrix ? (values[4] > 0 ? 0.0 : values[3] * 0.000019) : (values[2] > 0 ? 0.0036 : 0.00155);
        const auto frequency = tape ? 0.72 : bucket ? (values[4] > 0 ? 3.7 : 0.82) : matrix ? 0.30 : values[1];
        const auto base = tape || bucket ? values[2] * 0.001 : matrix ? 0.00038 + values[2] * 0.000052 : 0.0115;
        const auto opening = pole(tape ? 7300 - 4600 * wear : bucket ? 2700 : matrix ? 7300 : 5400);
        const auto springPole = pole(3100), bassPole = pole(tape ? 95 : 44);
        const auto inputGain = bucket ? juce::Decibels::decibelsToGain(values[5]) : 1.0f;
        const auto capacity = static_cast<int>(history.front().size());
        std::array peaks {0.0f, 0.0f, 0.0f};
        float inputPeak = 0.0f;
        std::array samples {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            for (size_t lane = 0; lane < states.size(); ++lane)
            {
                auto& dry = samples[lane][frame];
                auto& state = states[lane];
                auto& line = history[lane];
                const auto movement = modulation * std::sin(phase + lane * (tape ? 0.32 : 1.0));
                const auto flutter = tape ? wear * 0.00035 * std::sin(phase * 11 + lane * 0.13) : 0.0;
                const auto read = [&](double seconds) {
                    const auto offset = std::clamp(seconds * rate, 1.0, capacity - 2.0);
                    const auto count = static_cast<int>(offset);
                    if (count > ready) return 0.0f;
                    const auto index = (cursor + capacity - count) % capacity;
                    return std::lerp(line[static_cast<size_t>(index)],
                        count < ready ? line[static_cast<size_t>((index + capacity - 1) % capacity)] : 0.0f, static_cast<float>(offset - count));
                };
                auto delayed = 0.0f;
                if (tape)
                {
                    for (size_t head = 0; head < headSpacing.size(); ++head)
                        if ((mask & (1 << head)) != 0)
                        {
                            const auto sample = read(base * headSpacing[head] + movement + flutter);
                            delayed += sample * (1.0f - static_cast<float>(head) * 0.14f);
                            peaks[head] = std::max(peaks[head], std::abs(sample));
                        }
                    delayed *= headsGain;
                }
                else delayed = read(base + movement);
                auto coloured = filter(state.out, delayed, opening);
                if (tape || bucket) coloured -= filter(state.low, coloured, bassPole);
                const auto driven = dry * inputGain;
                if (bucket) inputPeak = std::max(inputPeak, std::abs(driven));
                const auto input = inputGain > 1.0f && std::abs(driven) > 0.8f
                    ? std::copysign(0.8f + 0.2f * std::tanh(5.0f * (std::abs(driven) - 0.8f)), driven) : driven;
                auto record = input + coloured * feedback * headsGain;
                if (tape) record = std::tanh(record * (1 + 0.5f * wear)) / (1 + 0.38f * wear);
                line[static_cast<size_t>(cursor)] = record;
                const auto reflected = spring > 0 ? filter(state.high, 0.65f * read(base + 0.031) -
                    0.42f * read(base + 0.049) + 0.24f * read(base + 0.075), springPole) : 0.0f;
                dry = tape || bucket ? dry + mix * coloured + spring * reflected : std::lerp(dry, coloured, mix);
            }
            if (++cursor == capacity) cursor = 0;
            ready = std::min(ready + 1, capacity);
            phase += juce::MathConstants<double>::twoPi * frequency / rate;
            if (phase >= juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
        }
        if (tape)
            for (size_t head = 0; head < heads.size(); ++head)
                heads[head].store(peaks[head], std::memory_order_relaxed);
        if (bucket)
            echoInput.store(std::max(inputPeak, echoInput.load(std::memory_order_relaxed) *
                static_cast<float>(std::exp(-audio.getNumSamples() / (0.24 * rate)))), std::memory_order_relaxed);
    }

    float inputLevel() const { return echoInput.load(std::memory_order_relaxed); }

private:
    float pole(double hz) const { return static_cast<float>(-std::expm1(-juce::MathConstants<double>::twoPi * std::min(hz, rate * 0.45) / rate)); }
    static float filter(float& state, float input, float step) { return state += step * (input - state); }
    struct State { float input = 0, dc = 0, low = 0, high = 0, out = 0; };
    std::array<State, 2> states {};
    std::array<std::atomic<float>, 3> heads {};
    std::atomic<float> echoInput {0};
    double rate = 48000, phase = 0;
};
}
