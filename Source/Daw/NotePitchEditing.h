#pragma once

#include "Session.h"

namespace studio
{
struct EditablePitchNote
{
    double first = 0, last = 0;
    int midi = 60;
    float shift = 0;
    NotePitchDetail detail;

    bool changesPitch() const { return shift != 0 || detail.changesPitch(); }
};

juce::String detectEditablePitchNotes(Clip, std::vector<EditablePitchNote>&, const std::atomic<bool>* cancel = nullptr);
juce::String renderEditablePitchNote(Clip&, const ClipProcessStep&, int64_t budget);
}
