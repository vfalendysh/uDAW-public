#pragma once

#include "Session.h"

namespace studio
{
juce::String renderClipProcesses(Clip&, std::vector<ClipProcessStep>, int64_t budget, bool append = false);
ClipProcessStep cleanupStep(const Clip&, CleanupSettings);
}
