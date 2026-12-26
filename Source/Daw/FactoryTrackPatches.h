#pragma once

#include "SoundLibrary.h"

namespace studio
{
inline constexpr int studioTrackPatchBase = 256;
inline constexpr int studioVocalPatchBase = 576;
void appendStudioTrackPatches(std::vector<TrackPatchEntry>&);
Track buildStudioTrackPatch(int preset);
}
