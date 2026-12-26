#pragma once

#include <juce_core/juce_core.h>

namespace studio
{
struct RecordingInput
{
    static constexpr auto systemDefault = "@windows-default";
    static constexpr auto applicationPrefix = "Application + children: ";
    static bool isApplication(const juce::String& route) { return route.startsWith(applicationPrefix); }
    juce::String device = systemDefault;
    int channel = 0;
    bool stereo = false, duplicate = false;

    bool usesInputPair() const { return stereo && !duplicate; }
    bool valid() const
    {
        return device.isNotEmpty() && (!duplicate || stereo) && channel >= 0 && channel <= (usesInputPair() ? 254 : 255);
    }
    bool operator==(const RecordingInput&) const = default;
};
}
