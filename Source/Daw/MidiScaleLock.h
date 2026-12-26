#pragma once

#include "../Shared/Dsp/MusicalKey.h"

namespace studio
{
enum class ScaleLockMode { highlight, editing, editingAndLive };
inline constexpr std::array scaleLockNames {"Highlight only", "Lock note editing", "Lock note editing and live input"};

inline bool validScaleLock(ScaleLockMode mode)
{
    return juce::isPositiveAndBelow(static_cast<int>(mode), static_cast<int>(scaleLockNames.size()));
}

inline bool locksMidiEditing(ScaleLockMode mode) { return mode != ScaleLockMode::highlight; }
}
