#pragma once

#include "MidiPattern.h"
#include <set>

namespace studio
{
enum class MidiQuantize { starts, ends, both };

struct MidiStrum
{
    enum class Direction { lowToHigh, highToLow };
    enum class Ends { move, fixed };

    Direction direction = Direction::lowToHigh;
    double spread = 0.125, curve = 0;
    Ends ends = Ends::move;
};

void quantizeMidiNotes(MidiPattern& pattern, const std::set<int>& selection, double step, double strength, MidiQuantize target);
void legatoMidiNotes(MidiPattern& pattern, const std::set<int>& selection);
void humanizeMidiNotes(MidiPattern& pattern, const std::set<int>& selection, double time, int velocity, juce::Random& random);
void adjustMidiVelocity(MidiPattern& pattern, const std::set<int>& selection, double scale, int offset);
void strumMidiNotes(MidiPattern& pattern, const std::set<int>& selection, MidiStrum settings);
void rampMidiNotes(MidiPattern& pattern, const std::set<int>& selection, double curve);
}
