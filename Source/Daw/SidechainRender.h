#pragma once

#include "Session.h"

namespace studio
{
// Preserve all source material and the evaluated processing needed to feed the selected render.
void includeSidechainRenderSources(Arrangement& render, const Arrangement& project);

// Freeze prints insert processing. The channel fader and Master still run on playback.
void prepareFreezeControls(Arrangement& render, const Arrangement& project);
}
