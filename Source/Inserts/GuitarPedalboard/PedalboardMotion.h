#pragma once

#include "PedalboardPitch.h"
#include <optional>

namespace studio
{
class PedalboardMotion
{
public:
    void prepare(double sampleRate, bool withVibrato)
    {
        rate = sampleRate;
        if (withVibrato)
            for (auto& line : delay) line.resize(static_cast<size_t>(std::ceil(rate * 0.045)) + 3);
        reset();
    }

    void reset()
    {
        phase = 0;
        split = {};
        cursor = filled = 0;
        sliceGain = 1;
        oscillator = secondsSinceCrossing = 0;
        envelope = tracked = previous = confidence = strength = 0;
        latchedPitch = latchedLevel = oscillatorPitch = 0;
    }

    void alignPhase(double cycles) { phase = cycles - std::floor(cycles); }

    void tremolo(juce::AudioBuffer<float>& audio, float speed, float depth, float crossover, bool square)
    {
        auto channels = pointers(audio);
        const auto crossoverWeight = pole(crossover);
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            const auto sine = std::sin(cycle * phase);
            const auto lfo = static_cast<float>(square ? std::tanh(5 * sine) : sine);
            const auto lowGain = 1.0f - depth * (0.5f + 0.5f * lfo);
            const auto highGain = 1.0f - depth * (0.5f - 0.5f * lfo);
            for (size_t side = 0; side < channels.size(); ++side)
            {
                auto& sample = channels[side][frame];
                split[side] += crossoverWeight * (sample - split[side]);
                sample = lowGain * split[side] + highGain * (sample - split[side]);
            }
            advance(speed / rate);
        }
    }

    void vibrato(juce::AudioBuffer<float>& audio, float speed, float milliseconds, float mix)
    {
        const auto length = static_cast<int>(delay[0].size());
        if (length == 0) return;
        auto channels = pointers(audio);
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            const auto offset = (0.012 + (milliseconds * 0.001) * std::sin(cycle * phase)) * rate;
            const auto tap = length + cursor - offset;
            const auto index = static_cast<int>(tap);
            const auto fraction = static_cast<float>(tap - index);
            for (size_t side = 0; side < channels.size(); ++side)
            {
                auto& sample = channels[side][frame];
                auto& line = delay[side];
                line[cursor] = sample;
                if (filled > offset)
                    sample = std::lerp(sample, std::lerp(line[index % length], line[(index + 1) % length], fraction), mix);
            }
            if (++cursor == length) cursor = 0;
            filled = std::min(filled + 1, length);
            advance(speed / rate);
        }
    }

    void slicer(juce::AudioBuffer<float>& audio, int pattern, int subdivision, float duty, float depth,
                double bpm, std::optional<double> quarter)
    {
        constexpr std::array<uint16_t, 4> patterns {0xffffu, 0x5ba5u, 0x2529u, 0x347fu};
        auto channels = pointers(audio);
        const auto divisions = static_cast<double>(subdivision);
        if (quarter)
        {
            phase = *quarter * divisions / 16;
            phase -= std::floor(phase);
        }
        const auto step = bpm * divisions / (960 * rate);
        const auto edge = pole(180);
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            const auto tick = phase * 16;
            const auto cell = static_cast<int>(tick);
            const auto open = ((patterns[static_cast<size_t>(pattern)] >> cell) & 1u) != 0 && tick - cell < duty;
            sliceGain += edge * ((open ? 1 : 1 - depth) - sliceGain);
            for (auto* channel : channels) channel[frame] *= sliceGain;
            advance(step);
        }
    }

    void feedback(juce::AudioBuffer<float>& audio, float level, float onsetMs, float sensitivity, int harmonic)
    {
        auto channels = pointers(audio);
        const auto gate = juce::Decibels::decibelsToGain(sensitivity);
        const auto smooth = pole(630);
        const auto levelRelease = pole(9);
        const auto rise = static_cast<float>(-std::expm1(-1000 / (onsetMs * rate)));
        const auto fall = pole(4);
        const auto elapsed = 1 / rate;
        const auto side = audio.getMagnitude(0, 0, audio.getNumSamples()) >= audio.getMagnitude(1, 0, audio.getNumSamples()) ? 0 : 1;
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            const auto held = trackPitch(channels[side][frame], smooth, levelRelease, elapsed, gate);
            const auto target = held ? std::min(0.3f, envelope * 1.65f) * level : 0.0f;
            strength += (target - strength) * (target > strength ? rise : fall);
            const auto wet = strength * static_cast<float>(std::sin(oscillator * cycle));
            oscillator += tracked * (harmonic + 1) * elapsed;
            oscillator -= std::floor(oscillator);
            for (auto* channel : channels) channel[frame] += wet;
        }
    }

    void heldFeedback(juce::AudioBuffer<float>& audio, float overtone, bool pressed)
    {
        auto channels = pointers(audio);
        const auto side = audio.getMagnitude(0, 0, audio.getNumSamples()) >= audio.getMagnitude(1, 0, audio.getNumSamples()) ? 0 : 1;
        const auto smooth = pole(630), envelopeRelease = pole(9), rise = pole(2.3), fall = pole(5);
        const auto elapsed = 1 / rate;
        if (!pressed) latchedPitch = 0;
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            if (secondsSinceCrossing >= 0.028) confidence = 0;
            const auto confident = trackPitch(channels[side][frame], smooth, envelopeRelease, elapsed, 0.004f);
            if (pressed && latchedPitch == 0 && confident)
            {
                latchedPitch = tracked;
                latchedLevel = std::clamp(envelope, 0.015f, 0.20f);
                oscillatorPitch = latchedPitch;
            }
            strength += pressed && latchedPitch > 0 ? rise * (latchedLevel - strength) : -fall * strength;
            const auto angle = oscillator * cycle;
            const auto wet = strength * static_cast<float>(std::lerp(std::sin(angle), std::sin(2 * angle), static_cast<double>(overtone)));
            oscillator += oscillatorPitch * elapsed;
            oscillator -= std::floor(oscillator);
            for (auto* channel : channels) channel[frame] += wet;
        }
    }

    void sweptFilter(juce::AudioBuffer<float>& audio, float speed, float depth)
    {
        auto channels = pointers(audio);
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            const auto weight = pole(1250 * std::exp2(2.1 * std::sin(cycle * phase)));
            for (size_t lane = 0; lane < channels.size(); ++lane)
            {
                auto& sample = channels[lane][frame];
                split[lane] += weight * (sample - split[lane]);
                sample = std::lerp(sample, split[lane], depth);
            }
            advance(speed / rate);
        }
    }

private:
    static constexpr auto cycle = juce::MathConstants<double>::twoPi;
    static std::array<float*, 2> pointers(juce::AudioBuffer<float>& audio) { return {audio.getWritePointer(0), audio.getWritePointer(1)}; }
    float pole(double hz) const { return static_cast<float>(-std::expm1(-cycle * hz / rate)); }
    bool trackPitch(float input, float smooth, float release, double elapsed, float gate)
    {
        split[0] += smooth * (input - split[0]);
        split[1] += 0.025f * smooth * (split[0] - split[1]);
        const auto filtered = split[0] - split[1];
        envelope = std::max(std::abs(filtered), envelope * (1 - release));
        secondsSinceCrossing = std::min(0.2, secondsSinceCrossing + elapsed);
        if (filtered > 0 && previous <= 0 && envelope >= gate)
        {
            if (secondsSinceCrossing >= 1.0 / 1400 && secondsSinceCrossing <= 1.0 / 48)
            {
                const auto pitch = static_cast<float>(1 / secondsSinceCrossing);
                const auto close = tracked > 0 && std::abs(pitch / tracked - 1) < 0.11f;
                tracked = close ? std::lerp(tracked, pitch, 0.24f) : pitch;
                confidence = close ? std::min(1.0f, confidence + 0.2f) : 0;
            }
            secondsSinceCrossing = 0;
        }
        previous = filtered;
        return envelope >= gate && confidence > 0.65f && secondsSinceCrossing < 0.028;
    }
    void advance(double amount)
    {
        phase += amount;
        if (phase >= 1) phase -= 1;
    }

    double rate = 48000, phase = 0, oscillator = 0, secondsSinceCrossing = 0;
    float sliceGain = 1, envelope = 0, tracked = 0, previous = 0, confidence = 0, strength = 0;
    float latchedPitch = 0, latchedLevel = 0, oscillatorPitch = 0;
    std::array<float, 2> split {};
    std::array<std::vector<float>, 2> delay;
    int cursor = 0, filled = 0;
};

class PedalboardOctaves
{
public:
    void prepare(double rate)
    {
        down.prepare(rate);
        up.prepare(rate);
        for (auto& line : dryHistory) line.resize(static_cast<size_t>(down.latency(PedalboardPitch::Quality::normal)));
        reset();
    }

    void reset()
    {
        down.reset();
        up.reset();
        position = samplesSeen = 0;
        activeQuality = PedalboardPitch::Quality::normal;
    }

    void process(juce::AudioBuffer<float>& audio, float dry, float downGain, float upGain, float level, PedalboardPitch::Quality quality, float lowerInterval = -12, float upperInterval = 12)
    {
        const auto delay = down.latency(quality);
        if (delay <= 0) return;
        if (std::exchange(activeQuality, quality) != quality) position = samplesSeen = 0;
        for (int offset = 0; offset < audio.getNumSamples(); offset += blockSize)
        {
            const auto count = std::min(blockSize, audio.getNumSamples() - offset);
            std::array<float*, 2> upperPointers {upper[0].data(), upper[1].data()};
            juce::AudioBuffer<float> octaveUp(upperPointers.data(), 2, count);
            juce::AudioBuffer<float> octaveDown(audio.getArrayOfWritePointers(), 2, offset, count);
            for (int side = 0; side < 2; ++side) octaveUp.copyFrom(side, 0, octaveDown, side, 0, count);
            for (int i = 0; i < count; ++i)
            {
                for (int side = 0; side < 2; ++side)
                {
                    auto& sample = dryHistory[side][position];
                    dryBlock[side][i] = samplesSeen >= delay ? sample : 0;
                    sample = octaveDown.getSample(side, i);
                }
                if (++position == delay) position = 0;
                samplesSeen = std::min(samplesSeen + 1, delay);
            }
            down.process(octaveDown, lowerInterval, downGain > 0 ? 1.0f : 0.0f, 1, quality);
            up.process(octaveUp, upperInterval, upGain > 0 ? 1.0f : 0.0f, 1, quality);
            for (int side = 0; side < 2; ++side)
            {
                auto* destination = octaveDown.getWritePointer(side);
                for (int i = 0; i < count; ++i)
                    destination[i] = level * (dry * dryBlock[side][i] + downGain * destination[i] + upGain * upper[side][i]);
            }
        }
    }

private:
    static constexpr int blockSize = 512;
    PedalboardPitch down, up;
    std::array<std::vector<float>, 2> dryHistory;
    std::array<std::array<float, blockSize>, 2> dryBlock {}, upper {};
    int position = 0, samplesSeen = 0;
    PedalboardPitch::Quality activeQuality = PedalboardPitch::Quality::normal;
};
}
