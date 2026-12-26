#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <cstdint>

namespace studio
{
class SignalEnvelope
{
public:
    static constexpr size_t width = 96;
    using Samples = std::array<juce::Range<float>, width>;

    void prepare(double rate)
    {
        interval = std::max(1, juce::roundToInt(rate * 0.01));
        reset();
    }

    void reset()
    {
        for (auto& point : points) point.store(neutral, std::memory_order_relaxed);
        position.store(0, std::memory_order_release);
        used = remaining = 0;
        low = high = 0.f;
    }

    void capture(const juce::AudioBuffer<float>& audio)
    {
        if (requested.load(std::memory_order_relaxed) && requested.exchange(false, std::memory_order_relaxed))
            remaining = interval * 40;
        const auto frames = std::min(audio.getNumSamples(), remaining);
        for (int offset = 0; offset < frames;)
        {
            const auto count = std::min(interval - used, frames - offset);
            for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            {
                const auto peaks = juce::FloatVectorOperations::findMinAndMax(audio.getReadPointer(channel, offset), count);
                low = std::min(low, peaks.getStart());
                high = std::max(high, peaks.getEnd());
            }
            offset += count;
            used += count;
            if (used == interval)
            {
                const auto current = position.load(std::memory_order_relaxed);
                points[current % width].store(pack(low, high), std::memory_order_relaxed);
                position.store(current + 1, std::memory_order_release);
                used = 0;
                low = high = 0.f;
            }
        }
        remaining -= frames;
    }

    uint32_t read(Samples& output) const
    {
        requested.store(true, std::memory_order_relaxed);
        const auto current = position.load(std::memory_order_acquire);
        for (size_t i = 0; i < width; ++i)
        {
            const auto pair = points[(current + i) % width].load(std::memory_order_relaxed);
            output[i] = {unpack(pair & 0xffffu), unpack(pair >> 16)};
        }
        return current;
    }

private:
    static uint32_t pack(float low, float high)
    {
        const auto encode = [](float amplitude) {
            return static_cast<uint32_t>(juce::roundToInt((std::clamp(amplitude, -1.f, 1.f) + 1.f) * 32767.f));
        };
        return encode(low) | (encode(high) << 16);
    }

    static float unpack(uint32_t amplitude) { return static_cast<float>(amplitude) / 32767.f - 1.f; }

    static constexpr uint32_t neutral = 32767u | (32767u << 16);
    std::array<std::atomic<uint32_t>, width> points {};
    std::atomic<uint32_t> position {0};
    mutable std::atomic<bool> requested {false};
    int interval = 480, used = 0, remaining = 0;
    float low = 0.f, high = 0.f;
};
}
