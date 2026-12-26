#pragma once

struct Track;

namespace studio
{
// Sampler bank A. Each four-pad row plays a vowel at root, minor third,
// fifth and octave. All sound material comes from uDAW's Vowel Keys engine.
Track buildVocalChopPatch();
}
