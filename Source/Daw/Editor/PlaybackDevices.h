#pragma once

#include "../RecordingDevices.h"

namespace studio::app
{
class PlaybackDevices final : public juce::AudioDeviceManager
{
public:
    juce::String configureCapture(const RecordingDevices::EnabledInputs& enabled);
    // A failed JUCE open clears the current device names. Keep the exact
    // setup for another explicit retry, without changing the saved setup.
    struct Retry
    {
        AudioDeviceSetup previous;
        juce::String type;

        juce::String reopen(auto& manager, bool busy, const auto& release)
        {
            if (busy) return tr("Stop playback and recording before reinitializing audio devices.");
            const auto setup = manager.getAudioDeviceSetup();
            if (setup.outputDeviceName.isNotEmpty() || setup.inputDeviceName.isNotEmpty() ||
                manager.getCurrentAudioDeviceType() != type)
            {
                previous = setup;
                type = manager.getCurrentAudioDeviceType();
            }
            release();
            if (previous.outputDeviceName.isEmpty() && previous.inputDeviceName.isEmpty())
                return tr("Choose an available playback device.");
            manager.closeAudioDevice();
            if (auto* driver = manager.getCurrentDeviceTypeObject()) driver->scanForDevices();
            const auto error = manager.setAudioDeviceSetup(previous, false);
            if (error.isNotEmpty()) return previous.outputDeviceName + " - " + error;
            if (!manager.getCurrentAudioDevice()) return tr("Could not open the selected playback device.");
            previous = {};
            return {};
        }
    } retry;
};
}
