#pragma once

#include "HostMacros.h"

namespace studio
{
class HostMacroMix
{
public:
    void prepare(const Arrangement&);
    float mixerOffset(int channel, AutomationParameter) const noexcept;
    std::span<const HostMacroParameterOffset> device(int channel, int insert) const noexcept;

private:
    static constexpr size_t channels = 65;
    static constexpr size_t maxOffsets = channels * HostMacroBank::count * HostMacro::maxAssignments;
    std::array<std::array<float, hostMixerTargets.size()>, channels> mixerOffsets {};
    std::array<HostMacroParameterOffset, maxOffsets> deviceOffsets {};
    size_t deviceCount = 0;
};

inline float applyHostMixerOffset(AutomationParameter parameter, float native, float offset) noexcept
{
    if (offset == 0) return native;
    const auto& field = automationFields[static_cast<size_t>(parameter)];
    const AutomationValueRange range{field.low, field.high};
    return range.denormalize(range.compose(range.normalize(native), std::nullopt, offset));
}
}
