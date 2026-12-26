#pragma once

#include <array>
#include <cmath>
#include <cstddef>

struct CueSend
{
    static constexpr size_t pairCount = 2;
    static constexpr int maxOutputChannels = 2 + 2 * static_cast<int>(pairCount);
    float level = 0, pan = 0;
    bool valid() const { return std::isfinite(level) && level >= 0 && level <= 1 && std::isfinite(pan) && pan >= -1 && pan <= 1; }
    bool operator==(const CueSend&) const = default;
};

using CueSends = std::array<CueSend, CueSend::pairCount>;
using CueMasters = std::array<float, CueSend::pairCount>;
inline constexpr CueMasters defaultCueMasters {1, 1};
