#pragma once

#include "Session.h"

namespace studio
{
inline void clearCopiedTrackAutomation(Track& track)
{
    track.frozen = false;
    track.automation = {};
    for (auto& slot : track.plugins) slot.automation.clear();
    if (track.instrument) track.instrument->automation.clear();
}
}
