#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <vector>

struct Arrangement;

namespace studio
{
struct ScoreNote
{
    double start = 0, end = 0;
    int pitch = 60;
    bool operator==(const ScoreNote&) const = default;
};

using AutoScore = std::vector<ScoreNote>;
constexpr size_t maximumScoreNotes = 4096;
bool validAutoScore(const AutoScore&);
bool hasAudioForAutoScore(const Arrangement&, int track);
juce::String transcribeAutoScore(const Arrangement&, int track, AutoScore&, const std::atomic<bool>& cancel,
                               double rangeStart = 0, double rangeEnd = 0);
}
