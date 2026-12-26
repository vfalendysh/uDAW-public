#pragma once

#include "MidiProcessors.h"

namespace studio::melody
{
inline constexpr auto type = "udaw.midi.seeded-melody";
inline constexpr int seedCount = 8;
inline constexpr int firstChoice = 20;

struct Step
{
    MidiProcessorNote voice;
    double lengthSeconds = 0;
};

using Phrase = std::array<Step, 4>;
const MidiProcessorSlot* active(const MidiProcessorSettings&);
Phrase generate(const MidiProcessorSettings&, const MidiProcessorSlot&, MidiProcessorTime, MidiProcessorNote);
}
