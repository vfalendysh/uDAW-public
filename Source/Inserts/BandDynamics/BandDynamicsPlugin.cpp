#include "BandDynamics.h"
#include "../../Shared/Ui/PluginAbout.h"

namespace studio
{
BandDynamics::BandDynamics()
{
    low = amount("low", "Low split", 120, 850, 1, 210, "Hz", .6f);
    high = amount("high", "High split", 1000, 12000, 1, 3400, "Hz", .6f);
    floor = amount("floor", "Noise floor", -90, -48, 1, -72, "dB");
    limit = amount("limit", "Lift limit", 0, 18, .1f, 6, "dB");
    mix = amount("mix", "Mix", 0, 100, 1, 85, "%");
    output = amount("output", "Output", -24, 6, .1f, 0, "dB");
    for (int i = 0; i < 3; ++i)
    {
        const auto label = juce::String(names[i]) + " ";
        const auto id = juce::String(names[i]).toLowerCase() + "-";
        controls[i] = {
            amount(id + "threshold", label + "threshold", -42, 0, .1f, -20, "dB"),
            amount(id + "up", label + "upward ratio", 1, 8, .1f, 1.3f, ":1", .55f),
            amount(id + "down", label + "downward ratio", 1, 16, .1f, 2.f, ":1", .5f),
            amount(id + "attack", label + "attack", 1, 250, 1, 15, "ms", .4f),
            amount(id + "release", label + "release", 10, 1500, 1, 150, "ms", .45f)
        };
    }
    setLatencySamples(DynamicsEngine::Split::latency);
}

bool BandDynamics::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto input = layout.getMainInputChannelSet();
    return input == layout.getMainOutputChannelSet() &&
           (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo());
}

void BandDynamics::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.band-dynamics", "Band Dynamics", 0x426e4479);
}

void BandDynamics::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, false);
}

void BandDynamics::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, true);
}

void BandDynamics::render(juce::AudioBuffer<float>& audio, bool bypass)
{
    if (audio.getNumChannels() == 0) return;
    const auto values = audition.playback(*this);
    DynamicsEngine::Controls settings {values.get(low), values.get(high), values.get(floor),
                                       values.get(limit), values.get(mix), values.get(output), {}};
    for (int i = 0; i < 3; ++i)
    {
        const auto& band = controls[i];
        settings.bands[i] = {values.get(band[0]), values.get(band[1]), values.get(band[2]),
                             values.get(band[3]), values.get(band[4])};
    }
    engine.process(audio, settings, bypass);
}
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::BandDynamics>();
}
