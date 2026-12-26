#include "SpectralDuck.h"
#include "../../Shared/Ui/PluginAbout.h"

namespace studio
{
SpectralDuck::SpectralDuck()
{
    // ParameterEffect already owns the main stereo pair. Add a single optional key.
    const auto added = addBus(true);
    jassert(added);
    juce::ignoreUnused(added);

    threshold = amount("threshold", "Threshold", -72, 0, .1f, -30, "dB");
    depth = amount("depth", "Depth", 0, 36, .1f, 12, "dB");
    attack = amount("attack", "Attack", 1, 250, 1, 12, "ms", .4f);
    release = amount("release", "Release", 10, 2000, 1, 140, "ms", .4f);
    low = amount("low", "Low edge", 20, 20000, 1, 30, "Hz", .24f);
    high = amount("high", "High edge", 20, 20000, 1, 18000, "Hz", .24f);
    spread = amount("spread", "Spread", 0, 100, 1, 22, "%");
    mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
    setLatencySamples(SpectralEngine::size);
}

bool SpectralDuck::canApplyBusCountChange(bool input, bool adding, BusProperties& bus)
{
    if (!adding || !canAddBus(input)) return false;
    bus = {"Sidechain", juce::AudioChannelSet::stereo(), false};
    return true;
}

bool SpectralDuck::isBusesLayoutSupported(const BusesLayout& layout) const
{
    if (layout.inputBuses.size() != 2 || layout.outputBuses.size() != 1) return false;
    const auto valid = [](const auto& set) {
        return set == juce::AudioChannelSet::mono() || set == juce::AudioChannelSet::stereo();
    };
    const auto& main = layout.inputBuses[0];
    const auto& key = layout.inputBuses[1];
    return valid(main) && main == layout.outputBuses[0] && (key.isDisabled() || valid(key));
}

void SpectralDuck::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.spectral-duck", "Spectral Duck", 0x5370446b);
}

void SpectralDuck::prepareToPlay(double sampleRate, int)
{
    engine.prepare(sampleRate);
}

void SpectralDuck::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, false);
}

void SpectralDuck::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, true);
}

void SpectralDuck::render(juce::AudioBuffer<float>& audio, bool bypass)
{
    const auto channels = getMainBusNumInputChannels();
    if (channels <= 0 || audio.getNumChannels() < channels) return;
    const auto keys = std::min(getChannelCountOfBus(true, 1), audio.getNumChannels() - channels);
    const auto values = audition.playback(*this);
    engine.process(audio, channels, keys,
                   {values.get(threshold), values.get(depth), values.get(attack), values.get(release),
                    values.get(low), values.get(high), values.get(spread), values.get(mix)}, bypass);
}
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::SpectralDuck>();
}
