#pragma once

#include "Session.h"

#include "SamplerVoices.h"

class GuitarRigProcessor
{
public:
    explicit GuitarRigProcessor(double sampleRate) : rate(sampleRate)
    {
        for (auto& side : chorusBuffer) side.resize(static_cast<size_t>(rate * 0.032) + 4);
        for (auto& side : delayBuffer) side.resize(static_cast<size_t>(rate * 0.365) + 4);
    }
    void reset()
    {
        // Old delay samples are ignored until the write head covers them again.
        chorusAt = delayAt = chorusHistory = delayHistory = 0;
        phase = 0;
        cabinetLow = cabinetHigh = {};
        envelope = 0;
        active = false;
    }
    void render(const std::optional<GuitarRig>& rig, bool enabled, float* left, float* right, int count)
    {
        if (!rig || !enabled)
        {
            if (active) reset();
            return;
        }
        if (activePedals != rig->pedals || activeOrder != rig->order)
        {
            reset();
            activePedals = rig->pedals;
            activeOrder = rig->order;
        }
        active = true;
        for (const auto pedal : rig->order)
        {
            if ((rig->pedals & (1 << pedal)) == 0) continue;
            const auto amount = rig->amounts[static_cast<size_t>(pedal)];
            switch (pedal)
            {
                case GuitarRig::drive:
                    for (int i = 0; i < count; ++i)
                    {
                        left[i] = saturation(left[i] * (1 + 7 * amount));
                        right[i] = saturation(right[i] * (1 + 7 * amount));
                    }
                    break;
                case GuitarRig::compressor:
                    for (int i = 0; i < count; ++i)
                    {
                        const auto detector = std::max(std::abs(left[i]), std::abs(right[i]));
                        envelope += (detector > envelope ? 0.07f : 0.002f) * (detector - envelope);
                        const auto reduction = 1 / (1 + amount * 5 * std::max(0.0f, envelope - 0.11f));
                        left[i] *= reduction;
                        right[i] *= reduction;
                    }
                    break;
                case GuitarRig::chorus:
                    runDelay(left, right, count, chorusBuffer, chorusAt, chorusHistory, amount, true);
                    break;
                case GuitarRig::delay:
                    runDelay(left, right, count, delayBuffer, delayAt, delayHistory, amount, false);
                    break;
                default: break;
            }
        }
        const auto ampScale = std::array{1.0f, 2.2f, 4.5f, 1.35f}[static_cast<size_t>(rig->amp)] * (1 + 4 * rig->gain);
        const auto outputGain = 2 * rig->level / std::sqrt(ampScale);
        const auto cabinet = std::array{4800.0, 3600.0, 2700.0, 20000.0}[static_cast<size_t>(rig->cabinet)];
        const auto microphone = std::array{1.0, 0.74, 1.24}[static_cast<size_t>(rig->microphone)];
        const auto coefficient = static_cast<float>(1 - std::exp(-juce::MathConstants<double>::twoPi *
            std::min(rate * 0.43, cabinet * microphone * (0.58 + 0.85 * rig->tone)) / rate));
        const auto body = rig->cabinet == 2 ? 0.34f : rig->cabinet == 3 ? 0.0f : 0.16f;
        for (size_t side = 0; side < 2; ++side)
        {
            auto* output = side == 0 ? left : right;
            for (int i = 0; i < count; ++i)
            {
                const auto drive = saturation(output[i] * ampScale);
                auto& low = cabinetLow[side];
                auto& high = cabinetHigh[side];
                low += coefficient * (drive - low);
                high += 0.013f * (low - high);
                output[i] = (low + body * high) * outputGain;
            }
        }
    }
private:
    static float saturation(float value) { return value / (1.0f + std::abs(value)); }
    using Delay = std::array<std::vector<float>, 2>;
    void runDelay(float* left, float* right, int count, Delay& buffer, int& cursor, int& ready, float amount, bool chorus)
    {
        const auto length = static_cast<int>(buffer[0].size());
        const auto fixed = static_cast<int>(rate * (0.14 + 0.2 * amount));
        const auto mix = chorus ? amount * 0.38f : amount * 0.54f;
        const auto feedback = chorus ? 0.0f : 0.22f + amount * 0.20f;
        for (int i = 0; i < count; ++i)
        {
            for (int side = 0; side < 2; ++side)
            {
                auto& sample = side == 0 ? left[i] : right[i];
                const auto activeDelay = chorus ? static_cast<int>(rate * (0.015 + 0.004 *
                    std::sin(phase + side * 1.7))) : fixed;
                const auto delayed = ready >= activeDelay ? buffer[side][(cursor + length - activeDelay) % length] : 0.0f;
                buffer[side][cursor] = sample + delayed * feedback;
                sample += delayed * mix;
            }
            if (++cursor == length) cursor = 0;
            if (ready < length) ++ready;
            if (chorus)
            {
                phase += 2.17 / rate;
                if (phase > juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
            }
        }
    }
    double rate, phase = 0;
    Delay chorusBuffer, delayBuffer;
    int chorusAt = 0, delayAt = 0, chorusHistory = 0, delayHistory = 0;
    std::array<float, 2> cabinetLow {}, cabinetHigh {};
    std::array<int, GuitarRig::pedalCount> activeOrder {};
    float envelope = 0;
    int activePedals = 0;
    bool active = false;
};
