#pragma once

#include "TempoMap.h"

class LoopTempoClock
{
public:
    LoopTempoClock(TempoMap timing, double origin, double first, double last)
        : map(timing), startBeat(map.quarterAtTime(origin)), startSection(map.atTime(first)),
          crossesTempoChange(startSection.seconds != map.atTime(last).seconds)
    {
    }

    double sinceStart(double time) const
    {
        if (crossesTempoChange) return map.quarterAtTime(time) - startBeat;
        return startSection.quarter + startSection.quartersAt(time) - startBeat;
    }

private:
    TempoMap map;
    double startBeat;
    TempoMap::Section startSection;
    bool crossesTempoChange;
};
