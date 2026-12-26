#pragma once

#include "PedalboardClassics.h"
#include <span>

namespace studio
{
class PedalboardExtensions
{
public:
    using Values = PedalboardExtras::Values;
    static bool usesDelay(PedalType type)
    {
        return type == PedalType::dimension || type == PedalType::touchEcho || type == PedalType::dualDigital ||
               type == PedalType::warpDelay || type == PedalType::glitchDelay || type == PedalType::bassChorus;
    }
    void prepare(double sampleRate) { rate = sampleRate; reset(); }
    void reset()
    {
        filters = {};
        phase = synthPhase = sinceCrossing = pitchHz = 0;
        previous = envelope = tracker = reference = 0;
        confidence = gateHold = 0;
        gain = 1;
        warp = bend = 0;
        echoLevel.store(0, std::memory_order_relaxed);
    }
    float trailLevel() const { return echoLevel.load(std::memory_order_relaxed); }

    void drive(PedalType type, juce::AudioBuffer<float>& audio, const Values& p)
    {
        const auto chainsaw = type == PedalType::chainsaw;
        const auto blend = type == PedalType::blendDrive;
        const auto turbo = type == PedalType::turboDrive && p[3] > 0;
        const auto lead = type == PedalType::crunchLead && p[3] > 0;
        const auto drive = db(p[1]);
        const auto level = db(p[0]);
        const auto inputPole = pole(chainsaw ? 84 : turbo || lead ? 160 : 96);
        const auto bass = pole(chainsaw ? 155 : 290);
        const auto upper = pole(chainsaw ? 1450 : 2350);
        const auto tone = pole(chainsaw ? 6900 : std::lerp(1500.0f, 7400.0f, p[2] / 100));
        for (size_t side = 0; side < filters.size(); ++side)
        {
            auto* samples = audio.getWritePointer(static_cast<int>(side));
            auto& f = filters[side];
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const auto x = (samples[i] - lp(f[0], samples[i], inputPole)) * drive;
                const auto soft = std::tanh(x * (lead ? 2.45f : 1.12f));
                const auto hard = std::clamp((turbo ? 2.0f : 1.35f) * x, -0.86f, 0.91f);
                auto signal = chainsaw ? std::tanh(x * 2.6f) : blend ? std::lerp(soft, hard, p[3] * 0.01f)
                    : type == PedalType::crunchLead ? soft : hard;
                const auto lows = lp(f[1], signal, bass);
                const auto highs = signal - lp(f[2], signal, upper);
                if (chainsaw) signal = 0.50f * signal + db(p[2]) * 0.35f * lows + db(p[3]) * 0.30f * highs;
                else if (turbo || lead) signal += (signal - lows - highs) * 0.54f;
                samples[i] = level * lp(f[3], signal, tone);
            }
        }
    }

    void delay(PedalType type, juce::AudioBuffer<float>& audio, const Values& p,
               PedalboardClassics::DelayLine& lines, int& cursor, int& ready)
    {
        const auto size = static_cast<int>(lines.front().size());
        if (size == 0) return;
        const bool dimension = type == PedalType::dimension, bass = type == PedalType::bassChorus;
        const bool touch = type == PedalType::touchEcho, dual = type == PedalType::dualDigital;
        const bool swell = type == PedalType::warpDelay, glitch = type == PedalType::glitchDelay;
        const auto preset = dimension ? static_cast<size_t>(p[0]) : 0;
        constexpr std::array depths {0.00075, 0.0014, 0.0022, 0.00325};
        const auto lfo = dimension ? std::array{0.27, 0.37, 0.48, 0.63}[preset] : bass ? p[1] : dual ? p[4] : 0.58;
        const auto mix = dimension ? std::array{0.27f, 0.32f, 0.38f, 0.44f}[preset] : p[0] * 0.01f;
        const auto feedback = touch ? p[2] * 0.01f : dual || swell ? p[1] * 0.01f : 0.0f;
        const auto base = touch ? p[1] * 0.001 : dual || swell || glitch ? p[2] * 0.001 : bass ? 0.017 : 0.012;
        const auto span = std::max(2, static_cast<int>(base * rate));
        const auto opening = pole(touch ? 3600 : dual ? p[5] : swell ? 6200 : 8800);
        const auto crossover = pole(bass ? p[3] : 230);
        const auto follow = pole(12), warpRamp = pole(1.3);
        std::array channels {audio.getWritePointer(0), audio.getWritePointer(1)};
        float peak = 0;
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const std::array dry {channels[0][i], channels[1][i]};
            if (touch) envelope += follow * (std::max(std::abs(dry[0]), std::abs(dry[1])) - envelope);
            if (swell) warp += warpRamp * (1 - warp);
            for (size_t side = 0; side < channels.size(); ++side)
            {
                auto& f = filters[side];
                auto& line = lines[side];
                const auto tap = [&](double seconds, size_t lane) {
                    const auto delay = std::clamp(seconds * rate, 1.0, size - 2.0);
                    const auto index = static_cast<int>(delay);
                    if (index > ready) return 0.0f;
                    const auto at = (cursor + size - index) % size;
                    return std::lerp(lines[lane][static_cast<size_t>(at)],
                        index < ready ? lines[lane][static_cast<size_t>((at + size - 1) % size)] : 0.0f,
                        static_cast<float>(delay - index));
                };
                const auto sine = std::sin(phase + side * 1.73);
                float wet;
                if (dimension)
                {
                    const auto a = tap(base + depths[preset] * sine, side);
                    const auto b = tap(base * 1.66 - depths[preset] * sine, 1 - side);
                    wet = 0.74f * a - 0.38f * b;
                }
                else if (touch)
                {
                    const auto stretch = 0.7 + std::min(0.5f, envelope * 1.8f);
                    const auto shimmer = 0.014 * (0.25 + p[3] * 0.01) * sine;
                    wet = 0.56f * tap(base * stretch + shimmer, side) +
                          0.29f * tap(base * 1.47 - shimmer, 1 - side) + 0.19f * tap(base * 2.12, side);
                }
                else if (dual)
                {
                    const auto offset = p[3] * 0.001;
                    wet = 0.62f * tap(base + 0.0027 * sine, side) +
                          0.50f * tap(base + offset - 0.0036 * sine, 1 - side);
                }
                else if (glitch)
                {
                    const auto repeat = std::max(1, static_cast<int>(p[1]));
                    const auto cell = static_cast<int>(phase) % repeat;
                    const auto frame = static_cast<int>(phase * span) % span;
                    const auto fade = std::min(1.0f, std::min(frame, span - 1 - frame) / std::max(1.0f, static_cast<float>(rate * 0.004)));
                    wet = tap((cell + 1.0) * base, p[3] > 0 && cell % 2 != 0 ? 1 - side : side) * fade;
                }
                else wet = tap(base + (bass ? p[2] * 0.000045 * sine : 0.0015 * sine), side);
                wet = lp(f[0], wet, opening);
                if (bass) wet -= lp(f[1], wet, crossover);
                const auto regeneration = swell ? std::lerp(feedback, std::min(0.95f, feedback + 0.27f), warp) : feedback;
                line[static_cast<size_t>(cursor)] = dry[side] + regeneration * wet;
                const auto direct = glitch ? 1.0f - mix * 0.55f : 1.0f;
                channels[side][i] = dry[side] * direct + (swell ? mix * (0.45f + 0.55f * warp) : mix) * wet;
                if (touch) peak = std::max(peak, std::abs(wet));
            }
            if (++cursor == size) cursor = 0;
            ready = std::min(ready + 1, size);
            if (glitch)
            {
                phase += 1.0 / span;
                if (phase >= std::max(1.0f, p[1])) phase -= std::max(1.0f, p[1]);
            }
            else
            {
                phase += circle * lfo / rate;
                if (phase >= circle) phase -= circle;
            }
        }
        if (touch) echoLevel.store(peak, std::memory_order_relaxed);
    }

    void keyedGate(juce::AudioBuffer<float>& audio, std::span<const float> clean, const Values& p)
    {
        const auto threshold = db(p[0]), floor = db(p[3]);
        const auto hold = juce::roundToInt(rate * p[1] * 0.001);
        const auto attack = pole(220);
        const auto release = static_cast<float>(-std::expm1(-1000 / (rate * p[2])));
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            if (clean[static_cast<size_t>(i)] >= threshold) gateHold = hold;
            else if (gateHold > 0) --gateHold;
            const auto target = gateHold > 0 ? 1.0f : floor;
            gain += (target - gain) * (target > gain ? attack : release);
            left[i] *= gain;
            right[i] *= gain;
        }
    }

    void shape(PedalType type, juce::AudioBuffer<float>& audio, const Values& p)
    {
        const bool limiter = type == PedalType::bassLimit;
        const bool synth = type == PedalType::bassSynth;
        const auto release = limiter ? static_cast<float>(-std::expm1(-1000 / (rate * p[1]))) : pole(11);
        const auto tracking = pole(600), cutoff = pole(synth ? p[3] : 4800);
        const auto accentPole = pole(950), dcPole = pole(68);
        const auto drive = db(p[1]), trim = db(p[3]);
        const auto ceiling = limiter ? db(p[0]) : 1.0f;
        const auto wet = synth || !limiter ? p[0] * 0.01f : 1.0f;
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto peak = std::max(std::abs(left[i]), std::abs(right[i]));
            envelope = std::max(peak, envelope * (1 - release));
            if (synth) track(0.5f * (left[i] + right[i]), tracking, 27, 440);
            synthPhase += synth && confidence >= 3 ? pitchHz * (p[2] > 0 ? 0.5 : 1.0) / rate : 0;
            synthPhase -= std::floor(synthPhase);
            const auto wave = synth && confidence >= 3 && sinceCrossing < 0.055
                ? static_cast<float>(p[1] == 0 ? std::sin(circle * synthPhase) : p[1] == 1 ?
                    (2 * synthPhase - 1) : std::tanh(6 * std::sin(circle * synthPhase))) * std::min(0.42f, envelope * 1.55f) : 0.0f;
            for (size_t side = 0; side < filters.size(); ++side)
            {
                auto& sample = side == 0 ? left[i] : right[i];
                auto& f = filters[side];
                if (limiter)
                {
                    auto limited = sample * std::min(1.0f, ceiling / std::max(ceiling, envelope));
                    limited += (limited - lp(f[0], limited, accentPole)) * p[2] * 0.006f;
                    sample = limited * trim;
                }
                else if (synth) sample = std::lerp(sample, lp(f[0], wave, cutoff), wet);
                else
                {
                    const auto driven = std::clamp(sample * drive, -1.0f, 1.0f);
                    const auto overtone = p[2] > 0 ? 1.9f * driven * driven * driven - 0.85f * driven
                                                   : 1.6f * driven * driven;
                    sample += wet * lp(f[0], overtone - lp(f[1], overtone, dcPole), cutoff);
                }
            }
        }
    }

    float harmonyShift(const juce::AudioBuffer<float>& audio, const Values& p)
    {
        if (p[5] > 0)
        {
            bend += static_cast<float>(-std::expm1(-audio.getNumSamples() / (rate * 0.077))) * (p[4] - bend);
            return bend;
        }
        constexpr std::array intervals {2, 4, -2};
        return scaleShift(audio, static_cast<int>(p[1]), static_cast<size_t>(p[2]), intervals[static_cast<size_t>(p[3])]);
    }

    float scaleHarmonyShift(const juce::AudioBuffer<float>& audio, const Values& p)
    {
        constexpr std::array intervals {-7, -5, -4, -3, -2, 2, 3, 4, 5, 7};
        return scaleShift(audio, static_cast<int>(p[2]), static_cast<size_t>(p[3]), intervals[static_cast<size_t>(p[4])]);
    }

private:
    float scaleShift(const juce::AudioBuffer<float>& audio, int key, size_t scaleIndex, int degrees)
    {
        const auto weight = pole(850);
        for (int i = 0; i < audio.getNumSamples(); ++i)
            track(0.5f * (audio.getSample(0, i) + audio.getSample(1, i)), weight, 55, 1300);
        if (pitchHz <= 0 || confidence < 2 || sinceCrossing > 0.045) return 0;
        const auto detected = juce::roundToInt(69 + 12 * std::log2(pitchHz / 440));
        static constexpr std::array<std::array<int, 7>, 8> scales {{
            {0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 9, 10}, {0, 1, 3, 5, 7, 8, 10},
            {0, 2, 4, 6, 7, 9, 11}, {0, 2, 4, 5, 7, 9, 10}, {0, 2, 3, 5, 7, 8, 11}, {0, 2, 3, 5, 7, 9, 11}}};
        const auto& scale = scales[scaleIndex];
        const auto relative = detected - key;
        const auto degreePitch = [&](int degree) {
            const auto octave = static_cast<int>(std::floor(degree / 7.0));
            return octave * 12 + scale[static_cast<size_t>(degree - octave * 7)];
        };
        const auto guess = static_cast<int>(std::floor(relative / 12.0)) * 7;
        auto closest = guess;
        for (int degree = guess - 1; degree <= guess + 7; ++degree)
            if (std::abs(degreePitch(degree) - relative) < std::abs(degreePitch(closest) - relative)) closest = degree;
        return static_cast<float>(degreePitch(closest + degrees) - relative);
    }

    static constexpr double circle = juce::MathConstants<double>::twoPi;
    float pole(double hz) const { return static_cast<float>(-std::expm1(-circle * std::min(rate * 0.45, hz) / rate)); }
    static float db(float decibels) { return juce::Decibels::decibelsToGain(decibels); }
    static float lp(float& state, float value, float amount) { return state += amount * (value - state); }
    void track(float sample, float amount, double low, double high)
    {
        const auto signal = lp(tracker, sample, amount) - lp(reference, tracker, amount * 0.035f);
        sinceCrossing = std::min(0.2, sinceCrossing + 1 / rate);
        if (previous <= 0 && signal > 0)
        {
            if (sinceCrossing >= 1 / high && sinceCrossing <= 1 / low && std::abs(tracker) + std::abs(reference) > 0.0001f)
            {
                const auto next = 1 / sinceCrossing;
                const auto stable = pitchHz > 0 && std::abs(next / pitchHz - 1) < 0.12;
                confidence = stable ? std::min(confidence + 1, 6) : 0;
                pitchHz = stable ? std::lerp(pitchHz, next, 0.27) : next;
            }
            else confidence = 0;
            sinceCrossing = 0;
        }
        previous = signal;
    }
    std::array<std::array<float, 4>, 2> filters {};
    std::atomic<float> echoLevel {0};
    double rate = 48000, phase = 0, synthPhase = 0, sinceCrossing = 0, pitchHz = 0;
    float previous = 0, envelope = 0, tracker = 0, reference = 0, gain = 1, warp = 0, bend = 0;
    int confidence = 0, gateHold = 0;
};
}
