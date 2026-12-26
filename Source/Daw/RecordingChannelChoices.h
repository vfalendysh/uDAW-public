#pragma once

#include "../Shared/Ui/UiLanguage.h"

namespace studio
{
inline constexpr int duplicateInputStart = 257;

inline void populateRecordingChannels(juce::ComboBox& channel, const juce::StringArray& channels,
                                      int selectedChannel, bool stereo, bool duplicate, bool selectAvailable = false)
{
    channel.clear(juce::dontSendNotification);
    channel.setTextWhenNoChoicesAvailable(tr("No inputs available"));
    const auto count = std::min(256, channels.size());
    const auto pairCount = std::max(0, count - 1);
    const auto stereoLabel = [](int first) {
        return tr("Stereo") + " " + juce::String(first + 1) + " + " + juce::String(first + 2);
    };
    for (int first = 0; first < (stereo ? pairCount : count); ++first)
        channel.addItem(stereo ? stereoLabel(first) + " (" + channels[first] + " / " + channels[first + 1] + ")"
                              : channels[first], first + 1);
    if (stereo)
    {
        if (pairCount > 0) channel.addSeparator();
        for (int first = 0; first < count; ++first)
            channel.addItem(trf("Duplicate {0} (L + R)", {channels[first]}), duplicateInputStart + first);
    }
    duplicate = stereo && (duplicate || (selectAvailable && selectedChannel == pairCount && count > 0));
    const auto id = selectedChannel + (duplicate ? duplicateInputStart : 1);
    if (!juce::isPositiveAndBelow(selectedChannel, stereo && !duplicate ? pairCount : count))
    {
        auto name = trf("Channel {0}", {juce::String(selectedChannel + 1)});
        if (duplicate) name = trf("Duplicate {0} (L + R)", {name});
        else if (stereo) name = stereoLabel(selectedChannel);
        channel.addItem(trf("{0} (unavailable)", {name}), id);
        channel.setItemEnabled(id, false);
    }
    channel.setSelectedId(id, juce::dontSendNotification);
    channel.setEnabled(channel.getNumItems() > 1);
}
}
