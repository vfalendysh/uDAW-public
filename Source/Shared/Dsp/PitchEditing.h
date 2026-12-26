#pragma once

#include "MusicalKey.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <span>

namespace studio
{
struct PitchDetail
{
    double strength = 0.75;
    double drift = 0;
    double vibrato = 0;
    double cents = 0;
};

inline std::optional<double> detectMonophonicFrequency(std::span<const float> samples, double rate,
                                                        int minLag, int maxLag, std::span<double> differences,
                                                        double minimumMeanPower = 1e-6)
{
    const auto length = static_cast<int>(samples.size()) - maxLag;
    if (length <= 0 || minLag < 2 || minLag >= maxLag || maxLag >= static_cast<int>(differences.size()))
        return {};
    double energy = 0;
    for (int i = 0; i < length; ++i)
        energy += samples[i] * samples[i];
    if (energy <= length * minimumMeanPower)
        return {};
    double sum = 0;
    for (int lag = 1; lag <= maxLag; ++lag)
    {
        double difference = 0;
        for (int i = 0; i < length; ++i)
        {
            const auto delta = samples[i] - samples[i + lag];
            difference += delta * delta;
        }
        sum += difference;
        differences[lag] = sum > 0 ? difference * lag / sum : 1.0;
    }
    for (int lag = minLag; lag < maxLag; ++lag)
        if (differences[lag] < 0.17 && differences[lag] <= differences[lag + 1] && differences[lag] < differences[lag - 1])
        {
            const auto left = differences[lag - 1], middle = differences[lag], right = differences[lag + 1];
            const auto period = lag + 0.5 * (left - right) / (left - 2 * middle + right);
            return rate / period;
        }
    return {};
}

inline int closestNote(double pitch, MusicalKey key)
{
    const auto nearest = juce::roundToInt(pitch);
    auto target = nearest;
    for (int note = nearest - 3; note <= nearest + 3; ++note)
        if (key.contains(note) && (!key.contains(target) || std::abs(note - pitch) < std::abs(target - pitch)))
            target = note;
    return target;
}

inline double smoothedPitch(std::span<const std::optional<double>> pitches, size_t index, size_t radius)
{
    const auto centre = *pitches[index];
    auto sum = centre * static_cast<double>(radius + 1);
    auto weight = radius + 1;
    for (const auto direction : {-1, 1})
        for (size_t distance = 1; distance <= radius; ++distance)
        {
            if ((direction < 0 && distance > index) ||
                (direction > 0 && distance >= pitches.size() - index)) break;
            const auto& pitch = pitches[direction < 0 ? index - distance : index + distance];
            if (!pitch || std::abs(*pitch - centre) > 1.25) break;
            const auto contribution = radius + 1 - distance;
            sum += *pitch * static_cast<double>(contribution);
            weight += contribution;
        }
    return sum / static_cast<double>(weight);
}
}
