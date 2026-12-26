#pragma once

#include "Session.h"

namespace studio
{
// Boundary N lies between input samples N - 1 and N. Candidate bounds are inclusive.
std::optional<int> nearestZeroCrossing(const juce::AudioBuffer<float>& samples, double desiredFrame,
                                       int firstBoundary, int lastBoundary, int radius);
std::optional<double> nearestClipZeroCrossing(const Clip&, double requested, TimeRange allowed, TempoMap);
}
