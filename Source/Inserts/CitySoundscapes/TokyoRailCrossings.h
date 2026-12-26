#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace studio::citySoundscapes
{
class TokyoRailCrossings
{
public:
    static constexpr size_t jointCount = 20;
    static constexpr int carCount = 3;
    static constexpr double jointSpacing = 12.0, carLength = 20.0;
    // Distance behind a car's first axle, in metres.
    static constexpr std::array carAxles {0.0, 2.2, 13.8, 16.0};
    static constexpr double trainLength = (carCount - 1) * carLength + carAxles.back();
    static constexpr double pathLength = (jointCount + 1) * jointSpacing + trainLength;

    static constexpr double position(size_t joint) noexcept
    {
        return (static_cast<double>(joint) - (jointCount - 1) * .5) * jointSpacing;
    }

    void reset(double distance) noexcept
    {
        next = static_cast<size_t>(std::lower_bound(events.begin(), events.end(), distance,
            [](const auto& event, double point) { return event.distance < point; }) - events.begin());
    }

    template <typename Strike>
    void advance(double distance, bool westbound, Strike&& strike) noexcept
    {
        while (next < events.size() && events[next].distance <= distance)
        {
            const auto& event = events[next++];
            const auto joint = westbound ? jointCount - 1 - event.joint : event.joint;
            strike(joint, event.axle);
        }
    }

private:
    struct Crossing
    {
        double distance = 0.0;
        size_t joint = 0, axle = 0;
    };

    static constexpr auto events = [] {
        std::array<Crossing, jointCount * carCount * carAxles.size()> result {};
        size_t index = 0;
        for (size_t joint = 0; joint < jointCount; ++joint)
            for (int car = 0; car < carCount; ++car)
                for (size_t axle = 0; axle < carAxles.size(); ++axle)
                    result[index++] = {(joint + 1) * jointSpacing + car * carLength + carAxles[axle],
                                       joint, static_cast<size_t>(car) * carAxles.size() + axle};
        std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
            return a.distance < b.distance;
        });
        return result;
    }();

    size_t next = 0;
};
}
