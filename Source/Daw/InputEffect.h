#pragma once

#include <algorithm>

enum class InputEffect { none, peakCap, softDrive, count };

inline float applyInputEffect(InputEffect effect, float sample)
{
    switch (effect)
    {
        case InputEffect::peakCap:
            return std::clamp(sample, -0.7079458f, 0.7079458f);
        case InputEffect::softDrive:
        {
            const auto driven = std::clamp(sample * 2.0f, -1.0f, 1.0f);
            return driven * (1.0f - driven * driven / 3.0f);
        }
        default:
            return sample;
    }
}
