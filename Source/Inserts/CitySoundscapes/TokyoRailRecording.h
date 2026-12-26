#pragma once

#include "../../Shared/Dsp/FieldRecording.h"

namespace studio::citySoundscapes::tokyoRecording
{
inline constexpr int impactCount = 8, impactFrames = 1728;

using fieldRecording::rate;
using fieldRecording::Sample;

Sample impact(int index) noexcept;
Sample rolling(bool express) noexcept;
Sample streetTraffic() noexcept;
Sample crosswalkCrowd() noexcept;
Sample crossingSignal(bool cuckoo) noexcept;
juce::String credits();
}
