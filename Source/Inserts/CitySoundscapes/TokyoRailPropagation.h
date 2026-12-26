#pragma once

#include "TokyoRailCrossings.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace studio::citySoundscapes
{
class TokyoRailPropagation
{
public:
    static constexpr double soundSpeed = 343.0;

    struct Output
    {
        std::array<float, 2> rolling {}, joints {};
    };

    void prepare(double sampleRate, double maxDistance)
    {
        rate = sampleRate;
        arrivals.resize(static_cast<size_t>(std::ceil(maxDistance * rate / soundSpeed)) + 3);
        reset();
    }

    void reset()
    {
        std::fill(arrivals.begin(), arrivals.end(), Output{});
        frame = 0;
        beginPass();
    }

    void beginPass() noexcept { moving = {}; }

    size_t delayFrames(double metres) const noexcept
    {
        return static_cast<size_t>(std::llround(metres * rate / soundSpeed));
    }

    void sendJoint(size_t delay, float sample, float pan) noexcept
    {
        auto& stereo = arrivals[(frame + delay) % arrivals.size()].joints;
        stereo[0] += sample * (.68f - .31f * pan);
        stereo[1] += sample * (.68f + .31f * pan);
    }

    // Resample the moving source at the listener using t_arrival = t_emitted + distance / c.
    // Arrivals bunch up on approach and spread out on departure, shifting the entire signal.
    void sendMoving(size_t car, double metres, float sample, float pan) noexcept
    {
        auto& source = moving[car];
        const std::array stereo {sample * (.68f - .31f * pan), sample * (.68f + .31f * pan)};
        const auto arrival = static_cast<double>(frame) + metres * rate / soundSpeed;
        if (source.hasPrevious)
        {
            for (; source.nextArrival <= arrival; ++source.nextArrival)
            {
                const auto fraction = static_cast<float>((source.nextArrival - source.previousArrival) / (arrival - source.previousArrival));
                auto& heard = arrivals[source.nextArrival % arrivals.size()].rolling;
                for (size_t channel = 0; channel < heard.size(); ++channel)
                    heard[channel] += std::lerp(source.previous[channel], stereo[channel], fraction);
            }
        }
        else
            source.nextArrival = static_cast<uint64_t>(std::ceil(arrival));

        source.hasPrevious = true;
        source.previousArrival = arrival;
        source.previous = stereo;
    }

    Output listen() noexcept
    {
        return std::exchange(arrivals[frame++ % arrivals.size()], {});
    }

private:
    struct MovingSource
    {
        std::array<float, 2> previous {};
        double previousArrival = 0;
        uint64_t nextArrival = 0;
        bool hasPrevious = false;
    };

    std::array<MovingSource, TokyoRailCrossings::carCount> moving;
    std::vector<Output> arrivals;
    double rate = 48000;
    uint64_t frame = 0;
};
}
