#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

namespace studio
{
struct AutomationValueRange
{
    float minimum = 0, maximum = 1, defaultValue = 0;
    int steps = 0;

    float normalize(float native) const noexcept
    {
        return maximum > minimum && std::isfinite(native)
            ? std::clamp((native - minimum) / (maximum - minimum), 0.f, 1.f) : 0.f;
    }

    float denormalize(float normalized) const noexcept
    {
        return minimum + (maximum - minimum) * std::clamp(normalized, 0.f, 1.f);
    }

    float quantize(float normalized) const noexcept
    {
        const auto value = std::clamp(normalized, 0.f, 1.f);
        return steps > 1 ? std::round(value * (steps - 1)) / (steps - 1) : value;
    }

    // Timeline automation replaces the saved value while active. The offset is
    // added in normalized units, then the destination clamps and snaps.
    float compose(float base, std::optional<float> timeline, float modulation = 0) const noexcept
    {
        const auto anchor = timeline.value_or(base);
        return quantize((std::isfinite(anchor) ? anchor : normalize(defaultValue)) +
                        (std::isfinite(modulation) ? modulation : 0.f));
    }
};
}
