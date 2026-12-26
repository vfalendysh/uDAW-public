#pragma once

#include <array>
#include <atomic>
#include <vector>

namespace studio::guitartab
{
// Times are in quarter notes, pitches in sounding MIDI note numbers.
struct Note
{
    double start = 0, length = 0;
    int pitch = 0;
};

struct Hit
{
    double start = 0, length = 0;
    int string = 0, fret = 0, pitch = 0;
};

struct Result
{
    std::vector<Hit> hits;
    int outside = 0, conflicts = 0;
};

// Tuning and string indices run from low to high. Fret zero is the capo.
// Returns hits in onset/pitch order, counting unreachable pitches separately
// from notes that did not fit alongside the other voices. Cancellation
// discards the entire result. A positive preferredPosition favors the four
// frets starting there, relative to the capo. Zero lets the hand settle freely.
Result assign(const std::vector<Note>& notes, const std::array<int, 6>& tuning, int capo,
              const std::atomic<bool>* cancel = nullptr, int preferredPosition = 0);
}
