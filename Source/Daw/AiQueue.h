#pragma once

#include "AiCommand.h"
#include <algorithm>
#include <iterator>

namespace ai
{
struct QueuedSelection
{
    struct AudioLocation
    {
        juce::Uuid source, track;
        double start, in, out;
        int lane, originalIndex;
    };

    std::optional<juce::Uuid> track, midiClip;
    bool master = false;
    std::vector<AudioLocation> clips;

    static QueuedSelection capture(const Arrangement& project, const Selection& selected)
    {
        QueuedSelection result;
        result.master = selected.master;
        if (juce::isPositiveAndBelow(selected.track, static_cast<int>(project.tracks.size())))
            result.track = project.tracks[static_cast<size_t>(selected.track)].id;
        if (juce::isPositiveAndBelow(selected.midiClip, static_cast<int>(project.midiClips.size())))
            result.midiClip = project.midiClips[static_cast<size_t>(selected.midiClip)].id;
        for (const auto index : selected.clips)
            if (juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size())))
            {
                const auto& clip = project.clips[static_cast<size_t>(index)];
                result.clips.push_back({clip.source->id, project.tracks[static_cast<size_t>(clip.track)].id,
                                        clip.start, clip.in, clip.out, clip.lane, index});
            }
        return result;
    }

    std::optional<Selection> resolve(const Arrangement& project) const
    {
        Selection result;
        result.master = master;
        if (track)
        {
            const auto found = std::find_if(project.tracks.begin(), project.tracks.end(),
                [&](const Track& item) { return item.id == *track; });
            if (found == project.tracks.end()) return {};
            result.track = static_cast<int>(found - project.tracks.begin());
        }
        if (midiClip)
        {
            const auto found = std::find_if(project.midiClips.begin(), project.midiClips.end(),
                [&](const MidiClip& item) { return item.id == *midiClip; });
            if (found == project.midiClips.end()) return {};
            result.midiClip = static_cast<int>(found - project.midiClips.begin());
        }
        for (const auto& location : clips)
        {
            const auto matches = [&](const Clip& clip) {
                return clip.source->id == location.source &&
                       project.tracks[static_cast<size_t>(clip.track)].id == location.track &&
                       clip.start == location.start && clip.in == location.in && clip.out == location.out && clip.lane == location.lane;
            };
            if (juce::isPositiveAndBelow(location.originalIndex, static_cast<int>(project.clips.size())) &&
                matches(project.clips[static_cast<size_t>(location.originalIndex)]))
            {
                result.clips.push_back(location.originalIndex);
                continue;
            }
            const auto found = std::find_if(project.clips.begin(), project.clips.end(), matches);
            if (found == project.clips.end() || std::find_if(std::next(found), project.clips.end(), matches) != project.clips.end())
                return {};
            result.clips.push_back(static_cast<int>(found - project.clips.begin()));
        }
        return result;
    }
};

struct QueuedCommand
{
    uint64_t id;
    juce::String command;
    QueuedSelection selection;
    bool autoApply = false;
    double playhead = 0.0;
    bool arrange = false;
    struct MixRevision
    {
        uint64_t plugins = 0;
        double rate = 0;
        bool operator==(const MixRevision&) const = default;
    };
    std::optional<MixRevision> mixRevision;
};
}
