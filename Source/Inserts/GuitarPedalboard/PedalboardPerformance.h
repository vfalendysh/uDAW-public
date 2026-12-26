#pragma once

#include "../../Shared/Dsp/DynamicsDSP.h"
#include "PedalboardExtras.h"

namespace studio
{
class PedalboardPerformance
{
public:
    using Values = PedalboardExtras::Values;

    void prepare(double sampleRate, bool needsRotary)
    {
        rate = sampleRate;
        if (needsRotary)
            for (auto& line : rotary.lines) line.resize(static_cast<size_t>(std::ceil(rate * 0.007)) + 2);
        reset();
    }

    void reset()
    {
        wahState = {};
        compressorReduction = 0;
        lamp = 0.5f;
        lampPhase = 0;
        filter = {};
        swellState = {};
        boostTone = {};
        rotary.phase = {};
        rotary.speed = {0.72f, 0.92f};
        rotary.crossover = {};
        rotary.mic = {};
        rotary.cursor = rotary.ready = 0;
    }

    void wah(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const juce::ScopedNoDenormals noDenormals;
        const auto mode = static_cast<int>(v[4]);
        const auto position = v[0] * 0.01f;
        const auto sensitivity = 1.0f + v[1] * 0.11f;
        const bool british = v[5] > 0;
        const auto damping = 1.0f / ((british ? 2.8f : 2.0f) + v[2] * 0.075f);
        const auto mix = v[3] * 0.01f;
        const auto attack = DynamicsProcessorState::coefficient(4, rate);
        const auto release = DynamicsProcessorState::coefficient(110, rate);
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto peak = std::max(std::abs(left[i]), std::abs(right[i]));
            follow(wahState.envelope, peak, attack, release);
            const auto motion = std::clamp(wahState.envelope * sensitivity, 0.0f, 1.0f);
            const auto sweep = mode == 0 ? position : std::clamp(position + (mode == 1 ? motion : -motion), 0.0f, 1.0f);
            const auto hz = british ? 355.0 * std::exp2(2.65 * sweep) : 290.0 * std::exp2(3.1 * sweep);
            const auto g = warped(hz);
            const auto scale = 1.0f / (1.0f + g * (g + damping));
            for (size_t lane = 0; lane < wahState.band.size(); ++lane)
            {
                auto& sample = lane == 0 ? left[i] : right[i];
                auto& band = wahState.band[lane];
                auto& low = wahState.low[lane];
                const auto high = sample - low;
                const auto nextBand = scale * (band + g * high);
                const auto nextLow = low + g * nextBand;
                band = 2.0f * nextBand - band;
                low = 2.0f * nextLow - low;
                sample = std::lerp(sample, 1.5f * damping * nextBand, mix);
            }
        }
    }

    void envelopeFilter(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const juce::ScopedNoDenormals guard;
        const int mode = static_cast<int>(v[4]), sweep = static_cast<int>(v[5]);
        const auto sensitivity = 1.0f + 0.13f * v[0];
        const auto damping = 1.0f / (0.72f + 0.064f * v[1]);
        const auto mix = 0.01f * v[3];
        const auto attack = DynamicsProcessorState::coefficient(3, rate);
        const auto decay = DynamicsProcessorState::coefficient(v[2], rate);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto peak = std::max(std::abs(audio.getSample(0, i)), std::abs(audio.getSample(1, i)));
            follow(wahState.envelope, peak, attack, decay);
            const auto amount = std::clamp(wahState.envelope * sensitivity, 0.0f, 1.0f);
            const auto travel = (sweep & 1) != 0 ? 1 - amount : amount;
            const auto g = warped((sweep >= 2 ? 380.0 : 145.0) * std::exp2(3.5 * travel));
            const auto scale = 1.0f / (1.0f + g * (g + damping));
            for (size_t ch = 0; ch < 2; ++ch)
            {
                const auto dry = audio.getSample(static_cast<int>(ch), i);
                auto& band = wahState.band[ch];
                auto& low = wahState.low[ch];
                const auto b = scale * (band + g * (dry - low));
                const auto l = low + g * b;
                band = 2 * b - band;
                low = 2 * l - low;
                const auto wet = mode == 0 ? l : mode == 1 ? b : dry - damping * b - l;
                audio.setSample(static_cast<int>(ch), i, std::lerp(dry, wet, mix));
            }
        }
    }

    void fetComp(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto input = juce::Decibels::decibelsToGain(v[0]);
        const auto output = juce::Decibels::decibelsToGain(v[1]);
        const auto attack = DynamicsProcessorState::coefficient(v[2], rate);
        const auto release = DynamicsProcessorState::coefficient(v[3], rate);
        const auto ratio = std::array{4, 8, 12, 20}[static_cast<size_t>(v[5])];
        const auto mix = 0.01f * v[4];
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto peak = input * std::max(std::abs(audio.getSample(0, i)), std::abs(audio.getSample(1, i)));
            const auto above = std::max(0.0f, juce::Decibels::gainToDecibels(peak) + 18.0f);
            follow(compressorReduction, above * (1.0f - 1.0f / ratio), attack, release);
            const auto gain = std::lerp(1.0f, input * output * juce::Decibels::decibelsToGain(-compressorReduction), mix);
            for (int ch = 0; ch < 2; ++ch)
                audio.setSample(ch, i, audio.getSample(ch, i) * gain);
        }
    }

    void envelopeTremolo(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto attack = DynamicsProcessorState::coefficient(14, rate);
        const auto release = DynamicsProcessorState::coefficient(180, rate);
        const auto mode = static_cast<int>(v[3]);
        const auto depth = v[1] * .01f;
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            const auto peak = std::max(std::abs(audio.getSample(0, frame)), std::abs(audio.getSample(1, frame)));
            follow(wahState.envelope, peak, attack, release);
            const auto response = std::clamp(wahState.envelope * v[2] * .05f, 0.f, 1.f);
            const auto speed = v[0] * (mode == 0 ? 1 + 1.25f * response : mode == 1 ? 1 - .7f * response : 1.f);
            const auto intensity = mode == 2 ? std::lerp(depth, 1.f, response) : depth;
            const auto gain = 1.f - intensity * static_cast<float>(.5 - .5 * std::sin(circle * filter.phase));
            audio.setSample(0, frame, audio.getSample(0, frame) * gain);
            audio.setSample(1, frame, audio.getSample(1, frame) * gain);
            step(filter.phase, speed / rate);
        }
    }

    void opticalTrem(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto rise = pole(26), fall = pole(12);
        const auto bias = (v[2] - 50) * 0.016f;
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto voltage = static_cast<float>(std::sin(circle * lampPhase)) + bias;
            const auto light = 0.5f + 0.5f * std::tanh(1.7f * voltage);
            lamp += (light > lamp ? rise : fall) * (light - lamp);
            const auto gain = 1.0f - v[1] * 0.01f * lamp * lamp;
            for (int ch = 0; ch < 2; ++ch)
                audio.setSample(ch, i, audio.getSample(ch, i) * gain);
            step(lampPhase, v[0] / rate);
        }
    }

    void phaseShift(juce::AudioBuffer<float>& audio, const Values& v, bool vibe, double centre = 880)
    {
        const juce::ScopedNoDenormals noDenormals;
        constexpr std::array stageCounts {4, 6, 8, 12};
        constexpr std::array vibeSpacing {0.57, 0.96, 1.67, 2.45};
        const auto stages = vibe ? 4 : stageCounts[static_cast<size_t>(v[4])];
        const auto advance = v[0] / rate;
        const auto depth = v[1] * 0.01f;
        const auto feedback = vibe ? 0.0f : v[2] * 0.01f;
        const auto mix = vibe ? (v[3] == 0 ? v[2] * 0.005f : v[2] * 0.01f) : v[3] * 0.005f;
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            for (size_t lane = 0; lane < filter.lanes.size(); ++lane)
            {
                auto& sample = lane == 0 ? left[i] : right[i];
                auto& state = filter.lanes[lane];
                const auto angle = circle * (filter.phase + lane * (vibe ? 0.04 : 0.085));
                auto wave = std::sin(angle) + (vibe ? 0.27 * std::sin(2 * angle - 0.4) : 0.0);
                if (!vibe)
                {
                    const double cycle = angle / circle - std::floor(angle / circle);
                    switch (static_cast<int>(v[5]))
                    {
                        case 1: wave = std::round(wave * 3) / 3; break;
                        case 2: wave = 2 * cycle - 1; break;
                        case 3: wave = 1 - 2 * cycle; break;
                        default: break;
                    }
                }
                const auto hz = (vibe ? 620.0 : centre) * std::exp2(2.0 * depth * wave);
                const auto g = warped(hz);
                const auto coefficient = (g - 1.0f) / (g + 1.0f);
                auto wet = sample + feedback * state.last;
                for (int stage = 0; stage < stages; ++stage)
                {
                    auto a = coefficient;
                    if (vibe)
                    {
                        const auto offset = warped(hz * vibeSpacing[static_cast<size_t>(stage)]);
                        a = (offset - 1) / (offset + 1);
                    }
                    auto& memory = state.allPass[static_cast<size_t>(stage)];
                    const auto output = a * wet + memory;
                    memory = wet - a * output;
                    wet = output;
                }
                state.last = std::clamp(wet, -8.0f, 8.0f);
                sample = std::lerp(sample, wet * (1.0f - 0.4f * feedback), mix);
            }
            step(filter.phase, advance);
        }
    }

    void alignPhase(double cycles) { filter.phase = cycles - std::floor(cycles); }

    void boost(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const auto level = juce::Decibels::decibelsToGain(v[0]);
        const auto mode = static_cast<int>(v[2]);
        const auto tilt = (v[1] - 50.0f) * 0.008f + (mode == 1 ? 0.42f : mode == 2 ? -0.26f : 0.0f);
        if (tilt == 0)
        {
            audio.applyGain(level);
            return;
        }
        const juce::ScopedNoDenormals noDenormals;
        const auto crossover = pole(mode == 1 ? 1100.0 : 750.0);
        for (size_t lane = 0; lane < boostTone.size(); ++lane)
        {
            auto* samples = audio.getWritePointer(static_cast<int>(lane));
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const auto dry = samples[i];
                auto& low = boostTone[lane];
                low += crossover * (dry - low);
                samples[i] = (dry + tilt * (dry - 2.0f * low)) * level;
            }
        }
    }

    void volumeSwell(juce::AudioBuffer<float>& audio, const Values& v)
    {
        const juce::ScopedNoDenormals noDenormals;
        const auto level = juce::Decibels::decibelsToGain(v[0]);
        const auto rise = static_cast<float>(1000.0 / (rate * v[1]));
        const auto decay = DynamicsProcessorState::coefficient(v[2], rate);
        const auto threshold = juce::Decibels::decibelsToGain(-24.0f - 0.43f * v[3]);
        const auto attack = DynamicsProcessorState::coefficient(1.4f, rate);
        const auto release = DynamicsProcessorState::coefficient(27, rate);
        const auto average = DynamicsProcessorState::coefficient(65, rate);
        const auto smooth = DynamicsProcessorState::coefficient(2.5f, rate);
        const auto automatic = v[4] == 0;
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        auto& state = swellState;
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto peak = std::max(std::abs(left[i]), std::abs(right[i]));
            follow(state.envelope, peak, attack, release);
            follow(state.average, peak, average, average);
            const auto playing = state.envelope > threshold;
            if (playing && (!state.playing || (state.cooldown == 0 && state.envelope > 2.3f * state.average)))
            {
                state.fade = 0;
                state.cooldown = static_cast<int>(rate * 0.075);
            }
            state.playing = playing;
            if (state.cooldown > 0) --state.cooldown;
            state.fade = playing ? std::min(1.0f, state.fade + rise) : state.fade * decay;
            const auto wanted = (automatic ? state.fade : 1.0f) * level;
            state.gain = wanted + (state.gain - wanted) * smooth;
            left[i] *= state.gain;
            right[i] *= state.gain;
        }
    }

    void rotarySpeaker(juce::AudioBuffer<float>& audio, const Values& v, float distance = 0, float driveDb = 0)
    {
        const juce::ScopedNoDenormals noDenormals;
        const auto fast = v[4] != 0;
        const auto depth = v[1] * 0.01f;
        const auto mix = v[2] * 0.01f;
        const auto balance = (v[3] - 50.0f) * 0.01f;
        const auto split = pole(830);
        const auto micTone = pole(9000 - 5700 * distance);
        const auto drive = juce::Decibels::decibelsToGain(driveDb);
        const auto makeup = 1 / std::sqrt(drive);
        const auto length = static_cast<int>(rotary.lines.front().size());
        const auto acceleration = std::array{pole(0.19), pole(0.47)};
        const auto target = fast ? std::array {4.8f, 6.7f} : std::array {0.72f, 0.92f};
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            for (size_t band = 0; band < rotary.phase.size(); ++band)
            {
                rotary.speed[band] += acceleration[band] * (target[band] * v[0] * 0.01f - rotary.speed[band]);
                step(rotary.phase[band], rotary.speed[band] / rate);
            }
            for (size_t lane = 0; lane < rotary.crossover.size(); ++lane)
            {
                auto& sample = lane == 0 ? left[i] : right[i];
                const auto input = driveDb > 0 ? makeup * std::tanh(drive * sample) : sample;
                auto& low = rotary.crossover[lane];
                low += split * (input - low);
                const std::array bands {low, input - low};
                auto wet = 0.0f;
                for (size_t band = 0; band < bands.size(); ++band)
                {
                    auto& line = rotary.lines[2 * lane + band];
                    const auto phase = circle * rotary.phase[band] + lane * (2.35 - 0.85 * distance);
                    const auto delay = rate * (0.0035 + std::sin(phase) * depth * (band == 0 ? 0.0009 : 0.0024));
                    const auto offset = std::clamp(static_cast<int>(delay), 1, length - 2);
                    const auto near = (rotary.cursor + length - offset) % length;
                    const auto distant = (near + length - 1) % length;
                    const auto tap = rotary.ready > offset ? std::lerp(line[near], line[distant], static_cast<float>(delay - offset)) : 0.0f;
                    const auto pan = 1.0f + depth * (1.0f - 0.52f * distance) * (band == 0 ? 0.22f : 0.52f) * static_cast<float>(std::cos(phase));
                    line[rotary.cursor] = bands[band];
                    wet += tap * pan * (band == 0 ? 1.0f - balance : 1.0f + balance);
                }
                rotary.mic[lane] += micTone * (wet - rotary.mic[lane]);
                sample = std::lerp(sample, std::lerp(wet, rotary.mic[lane], distance), mix);
            }
            if (++rotary.cursor == length) rotary.cursor = 0;
            rotary.ready = std::min(length, rotary.ready + 1);
        }
    }

private:
    static constexpr auto circle = juce::MathConstants<double>::twoPi;
    double rate = 48000;

    float pole(double frequency) const { return static_cast<float>(-std::expm1(-circle * frequency / rate)); }
    float warped(double frequency) const
    {
        return static_cast<float>(std::tan(juce::MathConstants<double>::pi * std::min(frequency / rate, 0.43)));
    }
    static void step(double& phase, double amount)
    {
        phase += amount;
        if (phase >= 1.0) phase -= 1.0;
    }
    static void follow(float& envelope, float peak, float attack, float release)
    {
        envelope = peak + (envelope - peak) * (peak > envelope ? attack : release);
    }

    struct { float envelope = 0; std::array<float, 2> band {}, low {}; } wahState;
    float compressorReduction = 0, lamp = 0.5f;
    double lampPhase = 0;
    struct AllPassLane { std::array<float, 12> allPass {}; float last = 0; };
    struct { std::array<AllPassLane, 2> lanes {}; double phase = 0; } filter;
    struct { float envelope = 0, average = 0, fade = 0, gain = 0; int cooldown = 0; bool playing = false; } swellState;
    std::array<float, 2> boostTone {};
    struct
    {
        std::array<std::vector<float>, 4> lines;
        std::array<double, 2> phase {};
        std::array<float, 2> speed {}, crossover {}, mic {};
        int cursor = 0, ready = 0;
    } rotary;
};
}
