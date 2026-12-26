#pragma once

#include "Session.h"

namespace studio::cleanup
{
enum class Action { keep, correct, remove };
enum class Scope { track, clips, range };
enum class Overlap { keep, trim, merge };

struct Options
{
    Scope scope = Scope::track;
    MusicalKey key;
    bool sectionKeys = false, preservePassing = true, duplicates = true;
    Action octaves = Action::correct, outside = Action::correct;
    Overlap overlap = Overlap::keep;
    int jump = 18, minimumMs = 0, velocity = 0, low = 0, high = 127;
};

struct Mark
{
    double start, length, duration;
    int original, pitch; // -1 for a removed note
    bool changed;
    int channel, velocity, newVelocity;
};

struct Result
{
    std::vector<MidiClip> replacements;
    std::vector<Mark> marks;
    int removed = 0, corrected = 0, skipped = 0;
    MidiPattern audition(bool after) const;
};

bool available(const Track&);
Result process(const Arrangement&, const Track&, const Options&, const std::vector<juce::Uuid>& selected);
}
