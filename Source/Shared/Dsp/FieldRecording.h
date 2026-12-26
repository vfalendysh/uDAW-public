#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <juce_core/juce_core.h>

namespace studio::fieldRecording
{
inline constexpr double rate = 24000;

struct Sample
{
    const char* pcm;
    int frames;
    int channels = 1;

    float at(double position, int channel = 0) const noexcept
    {
        const auto first = static_cast<int>(position);
        const auto next = first + 1 < frames ? first + 1 : 0;
        const auto decode = [&](int index) {
            return std::bit_cast<int16_t>(juce::ByteOrder::littleEndianShort(pcm + (index * channels + channel) * 2)) * (1.f / 32768.f);
        };
        return std::lerp(decode(first), decode(next), static_cast<float>(position - first));
    }
};
}
