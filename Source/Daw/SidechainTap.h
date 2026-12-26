#pragma once

#include <array>

namespace studio
{
enum class SidechainTap { preEffects, preFader, postFader };
inline constexpr std::array sidechainTapNames {"Pre-effects", "Pre-fader", "Post-fader"};

inline bool validSidechainTap(SidechainTap tap)
{
    const auto index = static_cast<int>(tap);
    return index >= 0 && index < static_cast<int>(sidechainTapNames.size());
}
}
