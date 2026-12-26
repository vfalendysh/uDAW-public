#include "PlaybackDevices.h"

namespace studio::app
{
juce::String PlaybackDevices::configureCapture(const RecordingDevices::EnabledInputs& enabled)
{
    auto* device = getCurrentAudioDevice();
    if (!device)
        return {};
    const auto previous = getAudioDeviceSetup();
    const bool useAsioInputs = device->getTypeName() == "ASIO" && enabled &&
        enabled->contains(RecordingDevices::asioRoute(device->getName()));
    juce::BigInteger inputs;
    if (useAsioInputs)
        inputs.setRange(0, std::min(256, device->getInputChannelNames().size()), true);
    if (previous.inputChannels == inputs)
        return {};
    auto setup = previous;
    setup.inputChannels = inputs;
    setup.useDefaultInputChannels = false;
    setup.inputDeviceName = inputs.isZero() ? juce::String{} : setup.outputDeviceName;
    if (const auto error = setAudioDeviceSetup(setup, true); error.isNotEmpty())
    {
        const auto restore = setAudioDeviceSetup(previous, true);
        return restore.isEmpty() ? error : error + "\n" + restore;
    }
    return {};
}
}
