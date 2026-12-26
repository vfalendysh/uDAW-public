#pragma once

#include "TokyoRailRecording.h"

namespace studio::citySoundscapes
{
enum class GardenRecording { bamboo, water, bowl, wind, chatter, floor };
tokyoRecording::Sample gardenRecording(GardenRecording sound) noexcept;
juce::String kyotoRecordingCredits();
}
