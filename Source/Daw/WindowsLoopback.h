#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

namespace WindowsLoopback
{
    std::unique_ptr<juce::AudioIODevice> create(const juce::String& name);
    std::unique_ptr<juce::AudioIODevice> createApplication(const juce::String& name, uint32_t pid, uint64_t created);
}
