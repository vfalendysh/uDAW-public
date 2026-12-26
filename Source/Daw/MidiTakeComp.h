#pragma once

#include "EditLockChecks.h"

namespace studio
{
inline std::optional<std::vector<MidiClip>> midiComp(const Arrangement& project, const MidiClip& take, TimeRange range)
{
    const auto timing = project.timing();
    const auto begin = range.valid() ? std::max(take.beat, timing.midiQuarterAtTime(range.start)) : take.beat;
    const auto end = range.valid() ? std::min(take.end(), timing.midiQuarterAtTime(range.end)) : take.end();
    auto comp = sliceMidiClip(take, begin, end, begin, false);
    if (!comp) return {};
    if (take.takeLane > 0) comp->compSource = CompSource{take.id, take.takeLane, begin - take.beat};
    comp->takeLane = 0;
    comp->starred = false;
    comp->muted = false;
    comp->clipGroup = juce::Uuid::null();
    comp->patternLink = juce::Uuid::null();
    std::vector<MidiClip> result;
    const auto savePiece = [&](const MidiClip& clip, double first, double last, bool keepId) {
        if (last - first < MidiPattern::minimumLength) return true;
        auto part = sliceMidiClip(clip, first, last, first, keepId);
        if (!part) return false;
        result.push_back(std::move(*part));
        return true;
    };
    for (const auto& clip : project.midiClips)
    {
        if (clip.track != take.track || clip.takeLane != 0 || clip.end() <= begin || clip.beat >= end)
        {
            result.push_back(clip);
            continue;
        }
        if (lockedClip(project, clip) || !savePiece(clip, clip.beat, begin, true) ||
            !savePiece(clip, end, clip.end(), clip.beat >= begin)) return {};
    }
    if (result.size() >= 4096) return {};
    result.push_back(std::move(*comp));
    return result;
}
}
