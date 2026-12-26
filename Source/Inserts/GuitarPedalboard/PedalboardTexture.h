#pragma once

#include "PedalboardExtras.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <signalsmith-linear/fft.h>
#include <algorithm>
#include <array>
#include <complex>
#include <utility>
#include <vector>

namespace studio
{
class PedalboardHold
{
public:
    void prepare(double sampleRate)
    {
        rate = sampleRate;
        fft.resize(juce::nextPowerOfTwo(std::clamp(juce::roundToInt(rate * 0.06), 1024, 8192)));
        frames = static_cast<int>(fft.size());
        hop = frames / 4;
        historySize = frames + hop;
        window.resize(frames);
        scratch.resize(frames);
        spectrum.resize(frames / 2);
        for (int i = 0; i < frames; ++i)
            window[i] = std::sin(juce::MathConstants<float>::pi * i / frames);
        for (auto& lane : lanes)
        {
            lane.history.resize(historySize);
            lane.output.resize(frames);
            lane.tone.resize(frames / 2);
            lane.advance.resize(frames / 2);
        }
        reset();
    }

    void reset()
    {
        inputAt = outputAt = ready = untilCapture = untilRender = 0;
        engaged = holding = waiting = false;
        gain = 0;
    }

    void process(juce::AudioBuffer<float>& audio, bool enabled, float level, float releaseMs)
    {
        if (frames == 0) return;
        if (enabled && !engaged)
        {
            waiting = true;
            untilCapture = 0;
        }
        if (!enabled) waiting = false;
        engaged = enabled;
        const auto fadeIn = static_cast<float>(1.0 / (0.035 * rate));
        const auto fadeOut = static_cast<float>(1.0 / (0.001 * (enabled ? 12.0f : releaseMs) * rate));
        const std::array output {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            for (size_t side = 0; side < lanes.size(); ++side)
                lanes[side].history[inputAt] = output[side][i];
            if (++inputAt == historySize) inputAt = 0;
            ready = std::min(historySize, ready + 1);

            if (waiting && ready == historySize && gain == 0 && --untilCapture <= 0)
            {
                waiting = !capture();
                untilCapture = hop;
            }
            if (!holding) continue;
            if (untilRender == 0) render();
            --untilRender;
            gain = enabled && !waiting ? std::min(1.0f, gain + fadeIn) : std::max(0.0f, gain - fadeOut);
            for (size_t side = 0; side < lanes.size(); ++side)
                output[side][i] += std::exchange(lanes[side].output[outputAt], 0.0f) * (level * gain);
            if (++outputAt == frames) outputAt = 0;
            if (gain == 0 && (!enabled || waiting)) holding = false;
        }
    }

private:
    using Bin = std::complex<float>;
    struct Lane
    {
        std::vector<float> history, output;
        std::vector<Bin> tone, advance;
    };

    void analyse(const Lane& lane, int start)
    {
        for (int i = 0; i < frames; ++i)
        {
            scratch[i] = lane.history[start] * window[i];
            if (++start == historySize) start = 0;
        }
        fft.fft(scratch.data(), spectrum.data());
        spectrum[0] = {};
    }

    bool capture()
    {
        double previousEnergy = 0, recentEnergy = 0;
        auto previous = inputAt;
        auto at = (inputAt + frames) % historySize;
        for (int i = 0; i < hop; ++i)
        {
            for (const auto& lane : lanes)
            {
                previousEnergy += lane.history[previous] * lane.history[previous];
                recentEnergy += lane.history[at] * lane.history[at];
            }
            if (++previous == historySize) previous = 0;
            if (++at == historySize) at = 0;
        }
        // Wait for signal in both analysis windows when armed before a strum.
        if (std::min(previousEnergy, recentEnergy) < 0.000002 * hop) return false;

        for (auto& lane : lanes)
        {
            analyse(lane, inputAt);
            std::copy(spectrum.begin(), spectrum.end(), lane.tone.begin());
            analyse(lane, (inputAt + hop) % historySize);
            for (size_t bin = 0; bin < spectrum.size(); ++bin)
            {
                const auto change = spectrum[bin] * std::conj(lane.tone[bin]);
                const auto strength = std::abs(change);
                const auto nominal = juce::MathConstants<float>::halfPi * static_cast<float>(bin % 4);
                lane.advance[bin] = strength > 1.0e-7f ? change / strength : std::polar(1.0f, nominal);
                lane.tone[bin] = spectrum[bin];
            }
            std::fill(lane.output.begin(), lane.output.end(), 0.0f);
        }
        outputAt = untilRender = 0;
        holding = true;
        return true;
    }

    void render()
    {
        // Four overlapping sine windows have a constant sum of squared weights.
        const auto scale = 0.5f / frames;
        for (auto& lane : lanes)
        {
            fft.ifft(lane.tone.data(), scratch.data());
            auto at = outputAt;
            for (int i = 0; i < frames; ++i)
            {
                lane.output[at] += scratch[i] * (window[i] * scale);
                if (++at == frames) at = 0;
            }
            for (size_t bin = 1; bin < lane.tone.size(); ++bin)
                lane.tone[bin] *= lane.advance[bin];
        }
        untilRender = hop;
    }

    signalsmith::linear::RealFFT<float> fft;
    std::array<Lane, 2> lanes;
    std::vector<float> window, scratch;
    std::vector<Bin> spectrum;
    double rate = 48000;
    int frames = 0, hop = 0, historySize = 0, inputAt = 0, outputAt = 0;
    int ready = 0, untilCapture = 0, untilRender = 0;
    float gain = 0;
    bool engaged = false, holding = false, waiting = false;
};

class PedalboardAcoustic
{
public:
    void prepare(double sampleRate)
    {
        rate = sampleRate;
        constexpr std::array bodyHz {180.0, 116.0, 285.0};
        constexpr std::array topHz {412.0, 328.0, 725.0};
        for (size_t i = 0; i < modes.size(); ++i)
        {
            modes[i].body.tune(bodyHz[i], 1.45, rate);
            modes[i].top.tune(topHz[i], 2.1, rate);
            modes[i].weight.reset(rate, 0.022);
        }
        for (auto& control : controls) control.reset(rate, 0.012);
        reset();
    }

    void reset()
    {
        dc = presence = highCut = {};
        for (auto& mode : modes) mode.body.state = mode.top.state = {};
        ready = false;
    }

    void process(juce::AudioBuffer<float>& audio, const PedalboardExtras::Values& values)
    {
        const juce::ScopedNoDenormals noDenormals;
        const auto selected = static_cast<size_t>(values[4]);
        const std::array target {values[0] * 0.01f, values[1] * 0.01f, values[2] * 0.01f,
                                 juce::Decibels::decibelsToGain(values[3])};
        for (size_t i = 0; i < controls.size(); ++i) set(controls[i], target[i]);
        for (size_t i = 0; i < modes.size(); ++i) set(modes[i].weight, i == selected ? 1.0f : 0.0f);
        ready = true;
        const auto low = pole(73.0);
        const auto edge = pole(1850.0);
        const auto high = pole(8200.0);
        const std::array samples {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto body = controls[0].getNextValue();
            const auto brightness = controls[1].getNextValue();
            const auto mix = controls[2].getNextValue();
            const auto level = controls[3].getNextValue();
            std::array<float, 3> weight;
            for (size_t mode = 0; mode < modes.size(); ++mode) weight[mode] = modes[mode].weight.getNextValue();
            for (size_t side = 0; side < samples.size(); ++side)
            {
                const auto dry = samples[side][i];
                dc[side] += low * (dry - dc[side]);
                const auto input = dry - dc[side];
                auto tone = 0.68f * input;
                for (size_t mode = 0; mode < modes.size(); ++mode)
                {
                    auto& profile = modes[mode];
                    const auto resonance = profile.body.process(input, side);
                    const auto wood = profile.top.process(input, side);
                    tone += weight[mode] * (resonance * (0.10f + body * (0.85f - 0.16f * mode)) + 0.23f * wood);
                }
                presence[side] += edge * (tone - presence[side]);
                const auto contour = (tone - presence[side]) * (0.20f + brightness * (0.95f + 0.8f * weight[2]));
                highCut[side] += high * (tone + contour - highCut[side]);
                samples[side][i] = std::lerp(dry, highCut[side] * level, mix);
            }
        }
    }

private:
    struct Resonance
    {
        void tune(double frequency, double q, double rate)
        {
            const auto angle = juce::MathConstants<double>::twoPi * std::min(frequency / rate, 0.45);
            const auto alpha = std::sin(angle) / (2 * q);
            b = alpha / (1 + alpha);
            a1 = -2 * std::cos(angle) / (1 + alpha);
            a2 = (1 - alpha) / (1 + alpha);
        }

        float process(float input, size_t side)
        {
            const auto out = b * input + state[side][0];
            state[side][0] = state[side][1] - a1 * out;
            state[side][1] = -b * input - a2 * out;
            return static_cast<float>(out);
        }

        std::array<std::array<double, 2>, 2> state {};
        double b = 0, a1 = 0, a2 = 0;
    };

    using Ramp = juce::SmoothedValue<float>;
    void set(Ramp& control, float value)
    {
        if (ready) control.setTargetValue(value);
        else control.setCurrentAndTargetValue(value);
    }

    float pole(double frequency) const
    {
        return static_cast<float>(-std::expm1(-juce::MathConstants<double>::twoPi * std::min(frequency / rate, 0.45)));
    }

    struct Mode { Resonance body, top; Ramp weight; };
    std::array<Mode, 3> modes;
    std::array<Ramp, 4> controls;
    std::array<float, 2> dc {}, presence {}, highCut {};
    double rate = 48000;
    bool ready = false;
};

class PedalboardDetune
{
public:
    void prepare(double sampleRate)
    {
        rate = sampleRate;
        sweep = static_cast<float>(0.032 * rate);
        for (auto& line : delay) line.resize(static_cast<size_t>(std::ceil(0.064 * rate)) + 2);
        for (auto& parameter : controls) parameter.reset(rate, 0.028);
        reset();
    }

    void reset()
    {
        cursor = filled = 0;
        phase = {0.18f, 0.68f};
    }

    void process(juce::AudioBuffer<float>& audio, const PedalboardExtras::Values& values)
    {
        const auto up = std::exp2(values[0] / 1200.0f);
        const std::array wanted {(1.0f - up) / sweep, (1.0f - 1.0f / up) / sweep,
                                 values[1] * 0.01f, static_cast<float>(values[2] * 0.001 * rate), values[3] * 0.01f};
        for (size_t i = 0; i < controls.size(); ++i)
            if (filled == 0) controls[i].setCurrentAndTargetValue(wanted[i]);
            else controls[i].setTargetValue(wanted[i]);

        const std::array samples {audio.getWritePointer(0), audio.getWritePointer(1)};
        const auto length = static_cast<int>(delay[0].size());
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto shiftUp = controls[0].getNextValue();
            const auto shiftDown = controls[1].getNextValue();
            const auto mix = controls[2].getNextValue();
            const auto offset = controls[3].getNextValue();
            const auto width = controls[4].getNextValue();
            std::array<float, 2> wet;
            for (size_t side = 0; side < samples.size(); ++side)
            {
                const auto p = phase[side];
                const auto other = p < 0.5f ? p + 0.5f : p - 0.5f;
                const auto overlap = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * p);
                wet[side] = std::lerp(tap(side, offset + other * sweep, length), tap(side, offset + p * sweep, length), overlap);
                delay[side][cursor] = samples[side][i];
            }
            if (++cursor == length) cursor = 0;
            filled = std::min(filled + 1, length);
            phase[0] += shiftUp;
            phase[1] += shiftDown;
            if (phase[0] < 0) phase[0] += 1;
            if (phase[1] >= 1) phase[1] -= 1;
            const auto mid = 0.5f * (wet[0] + wet[1]);
            for (size_t side = 0; side < samples.size(); ++side)
                samples[side][i] = std::lerp(samples[side][i], std::lerp(mid, wet[side], width), mix);
        }
    }

private:
    float tap(size_t side, float samplesBack, int length) const
    {
        const auto whole = std::max(1, static_cast<int>(samplesBack));
        if (filled < whole) return 0;
        const auto index = (cursor + length - whole) % length;
        const auto before = filled > whole ? delay[side][(index + length - 1) % length] : 0.0f;
        return std::lerp(delay[side][index], before, std::max(0.0f, samplesBack - whole));
    }

    std::array<std::vector<float>, 2> delay;
    std::array<juce::SmoothedValue<float>, 5> controls;
    std::array<float, 2> phase {};
    double rate = 48000;
    float sweep = 0;
    int cursor = 0, filled = 0;
};
}
