#pragma once

#include "Session.h"

namespace studio
{
struct ClipAutomationTransfer
{
    juce::Uuid track {juce::Uuid::null()};
    TimeRange interval;
    double shift = 0;
    bool musical = false, copy = false;
    juce::Uuid target {juce::Uuid::null()};
};

struct ClipAutomationPlan
{
    std::vector<Track> tracks;
    bool skippedDevice = false;
};

Session::AutomationClipSpan clipAutomationSpan(const Arrangement&, const Clip&);
Session::AutomationClipSpan clipAutomationSpan(const MidiClip&);
ClipAutomationTransfer audioAutomationTransfer(const Arrangement&, const Clip& from, const Clip& to, bool copy = false);
ClipAutomationTransfer midiAutomationTransfer(const MidiClip& from, const MidiClip& to, bool copy = false);
std::optional<ClipAutomationPlan> stageClipAutomation(const Arrangement&, std::span<const ClipAutomationTransfer>,
                                                       std::span<const Track> newTracks = {});
bool applyClipAutomation(Arrangement&, ClipAutomationPlan);
}
