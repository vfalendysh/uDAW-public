#pragma once

#include "SoundDesign.h"
#include <optional>

namespace studio
{
std::optional<int> estimateSamplerRoot(const SampleInstrument&);
}
