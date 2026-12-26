#pragma once

#include "Session.h"

namespace studio
{
inline bool lockedClip(const Arrangement& project, const Clip& clip, bool position = true)
{
    return preventsEdit(clip.editLock, position) || preventsEdit(project.tracks[static_cast<size_t>(clip.track)].editLock, position);
}

inline bool lockedClip(const Arrangement& project, const MidiClip& clip, bool position = true)
{
    return preventsEdit(clip.editLock, position) || std::any_of(project.tracks.begin(), project.tracks.end(), [&](const auto& track) {
        return track.id == clip.track && preventsEdit(track.editLock, position);
    });
}

inline bool changesPlacement(const Clip& before, const Clip& after)
{
    return before.start != after.start || std::abs(before.end() - after.end()) > 1e-8 ||
           before.track != after.track || before.lane != after.lane;
}

inline bool changesPlacement(const MidiClip& before, const MidiClip& after)
{
    return before.beat != after.beat || before.length != after.length || before.track != after.track || before.takeLane != after.takeLane;
}

inline bool mayRemoveTrackContent(const Arrangement& project, int index)
{
    const auto& track = project.tracks[static_cast<size_t>(index)];
    return track.editLock == EditLock::none &&
           std::none_of(project.clips.begin(), project.clips.end(), [&](const auto& clip) {
               return clip.track == index && clip.editLock != EditLock::none;
           }) && std::none_of(project.midiClips.begin(), project.midiClips.end(), [&](const auto& clip) {
               return clip.track == track.id && clip.editLock != EditLock::none;
           });
}

inline constexpr auto unlockPositionMessage = "Unlock affected clips or tracks before changing their position.";
}
