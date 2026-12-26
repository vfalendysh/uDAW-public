#pragma once

#include "Session.h"

namespace studio
{
template <typename ClipType>
void assignCopiedClipGroup(ClipType& clip, std::map<juce::Uuid, juce::Uuid>& groups)
{
    if (!clip.clipGroup.isNull())
        clip.clipGroup = groups.try_emplace(clip.clipGroup).first->second;
}

inline std::vector<int> groupedAudioClips(const std::vector<Clip>& clips, int selected)
{
    const auto& group = clips[static_cast<size_t>(selected)].clipGroup;
    std::vector<int> result;
    if (!group.isNull())
        for (int index = 0; index < static_cast<int>(clips.size()); ++index)
            if (index != selected && clips[static_cast<size_t>(index)].clipGroup == group)
                result.push_back(index);
    result.push_back(selected);
    return result;
}

inline std::vector<juce::Uuid> groupedMidiClips(const std::vector<MidiClip>& clips, const MidiClip& selected)
{
    std::vector<juce::Uuid> result;
    if (!selected.clipGroup.isNull())
        for (const auto& clip : clips)
            if (clip.id != selected.id && clip.clipGroup == selected.clipGroup)
                result.push_back(clip.id);
    result.push_back(selected.id);
    return result;
}
}
