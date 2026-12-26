#pragma once

#include <array>

namespace studio::helix13
{
// Compatibility contract shared with the host's built-in project importer.
inline constexpr auto instrumentId = "udaw.helix-13";
inline constexpr auto productName = "uDAW Helix 13";
inline constexpr int stateTag = 1301;
inline constexpr std::array parameterIds {
    "hold", "timing", "phase", "wave", "pluck", "cutoff", "lfo", "attack", "decay", "sustain", "release",
    "delay", "room", "level", "drive", "motion", "filter", "harmony", "driveLock", "motionLock",
    "filterLock", "harmonyLock", "step01", "step02", "step03", "step04", "step05", "step06",
    "step07", "step08", "step09", "step10", "step11", "step12", "step13"
};
}
