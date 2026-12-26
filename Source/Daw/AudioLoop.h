#pragma once

#include <cmath>
#include <algorithm>

struct AudioLoop
{
    double begin = 0, end = 0;
    double cycleBeats = 0;
    bool operator==(const AudioLoop&) const = default;

    double length() const { return end - begin; }
    bool followsTempo() const { return cycleBeats > 0; }
    double sourceSecondsPerBeat() const { return length() / cycleBeats; }

    double sourceTime(double offset) const
    {
        const auto phase = std::fmod(offset, length());
        return begin + (phase < 0 ? phase + length() : phase);
    }

    struct SamplePoint { int lower, upper; float fraction; };

    SamplePoint samplePoint(double offset, double rate, int last) const
    {
        const auto at = std::min(static_cast<double>(last), sourceTime(offset) * rate);
        const auto lower = static_cast<int>(at);
        const auto upper = lower + 1 >= end * rate ? static_cast<int>(begin * rate) : std::min(last, lower + 1);
        return {lower, upper, static_cast<float>(at - lower)};
    }
};
