#include "CarrierVoice.h"
#include "../../Shared/Ui/PluginAbout.h"

namespace studio
{
CarrierVoice::CarrierVoice()
{
    // ParameterEffect already owns the main stereo pair. Add a single optional key.
    const auto added = addBus(true);
    jassert(added);
    juce::ignoreUnused(added);

    pitch = amount("pitch", "Synth pitch", 45, 550, 1, 110, "Hz", .6f);
    drive = amount("drive", "Drive", -12, 24, .1f, 3, "dB");
    attack = amount("attack", "Attack", 1, 120, 1, 4, "ms", .45f);
    release = amount("release", "Release", 8, 360, 1, 55, "ms", .5f);
    shift = amount("shift", "Shift", -4, 4, .1f, 0, "bands");
    tilt = amount("tilt", "Tilt", -12, 12, .1f, 3, "dB");
    mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
    output = amount("output", "Output", -24, 6, .1f, -3, "dB");
    source = options("source", "Carrier", {"Self", "Synth", "Noise", "External"}, 1);
}

bool CarrierVoice::canApplyBusCountChange(bool input, bool adding, BusProperties& bus)
{
    if (!adding || !canAddBus(input)) return false;
    bus = {"Sidechain", juce::AudioChannelSet::stereo(), false};
    return true;
}

bool CarrierVoice::isBusesLayoutSupported(const BusesLayout& layout) const
{
    if (layout.inputBuses.size() != 2 || layout.outputBuses.size() != 1) return false;
    const auto valid = [](const auto& set) {
        return set == juce::AudioChannelSet::mono() || set == juce::AudioChannelSet::stereo();
    };
    const auto& main = layout.inputBuses[0];
    const auto& key = layout.inputBuses[1];
    return valid(main) && main == layout.outputBuses[0] && (key.isDisabled() || valid(key));
}

void CarrierVoice::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.carrier-voice", "Carrier Voice", 0x43725663);
}

void CarrierVoice::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, false);
}

void CarrierVoice::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, true);
}

void CarrierVoice::render(juce::AudioBuffer<float>& audio, bool bypass)
{
    const auto channels = getMainBusNumInputChannels();
    if (channels <= 0 || audio.getNumChannels() < channels) return;
    const auto keys = std::min(getChannelCountOfBus(true, 1), audio.getNumChannels() - channels);
    const auto values = audition.playback(*this);
    engine.process(audio, channels, keys,
                   {values.get(pitch), values.get(drive), values.get(attack), values.get(release), values.get(shift),
                    values.get(tilt), values.get(mix), values.get(output), values.get(source)}, bypass);
}
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::CarrierVoice>();
}
