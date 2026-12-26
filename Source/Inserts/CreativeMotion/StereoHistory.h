#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace studio::creative
{
class StereoHistory
{
public:
    void prepare(double rate, double seconds)
    {
        frames = std::max(4, static_cast<int>(std::ceil(rate * seconds)));
        for (auto& channel : data) channel.resize(static_cast<size_t>(frames));
        clear();
    }

    void clear()
    {
        for (auto& channel : data) std::fill(channel.begin(), channel.end(), 0.f);
        discard();
    }

    void discard() { written = cursor = 0; }

    void push(float left, float right)
    {
        data[0][static_cast<size_t>(cursor)] = left;
        data[1][static_cast<size_t>(cursor)] = right;
        if (++cursor == frames) cursor = 0;
        written = std::min(written + 1, frames);
    }

    double wrap(double frame) const
    {
        if (frame < 0.0) return frame + frames;
        if (frame >= frames) return frame - frames;
        return frame;
    }

    std::array<float, 2> read(double frame) const
    {
        const auto first = static_cast<size_t>(frame);
        const auto next = first + 1 < static_cast<size_t>(frames) ? first + 1 : 0;
        const auto t = static_cast<float>(frame - first);
        return {std::lerp(data[0][first], data[0][next], t), std::lerp(data[1][first], data[1][next], t)};
    }

    int head() const { return cursor; }
    int ready() const { return written; }
    bool prepared() const { return frames != 0; }

private:
    std::array<std::vector<float>, 2> data;
    int frames = 0, cursor = 0, written = 0;
};

inline float randomUnit(uint32_t& seed)
{
    seed = seed * 1664525u + 1013904223u;
    return static_cast<float>(seed >> 8) * (1.f / 16777216.f);
}
}
