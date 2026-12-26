#include "BandDrive.h"
#include "../../Shared/Ui/PluginAbout.h"

namespace studio
{
BandDrive::BandDrive()
{
    constexpr std::array<float, 6> initial {4, 8, 10, 6, 4, 3};
    constexpr std::array<int, 6> types {1, 2, 1, 3, 2, 1};
    constexpr std::array<float, 5> low {50, 310, 1210, 4110, 7510};
    constexpr std::array<float, 5> high {300, 1200, 4100, 7500, 16000};
    constexpr std::array<float, 5> hz {210, 900, 3400, 6400, 10000};
    count = options("count", "Bands", {"4", "5", "6"}, 2);
    for (int j = 0; j < 6; ++j)
    {
        const auto n = juce::String(j + 1);
        drive[j] = amount("drive-" + n, "Drive " + n, 0, 30, .1f, initial[j], "dB");
    }
    mix = amount("mix", "Mix", 0, 100, 1, 75, "%");
    output = amount("output", "Output", -24, 6, .1f, -2, "dB");
    for (int j = 0; j < 6; ++j)
    {
        const auto n = juce::String(j + 1);
        circuit[j] = parameter<juce::AudioParameterChoice>("type-" + n, "Circuit " + n,
            juce::StringArray{tr("Clean"), tr("Round"), tr("Soft"), tr("Clip"), tr("Fold")}, types[j]);
    }
    for (int j = 0; j < 5; ++j)
    {
        const auto n = juce::String(j + 1);
        splits[j] = amount("split-" + n, "Crossover " + n, low[j], high[j], 1, hz[j], "Hz", .7f);
    }
    setLatencySamples(DriveEngine::latency);
}

bool BandDrive::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto main = layout.getMainInputChannelSet();
    return main == layout.getMainOutputChannelSet() &&
           (main == juce::AudioChannelSet::mono() || main == juce::AudioChannelSet::stereo());
}

void BandDrive::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.band-drive", "Band Drive", 0x426e4472);
}

void BandDrive::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, false);
}

void BandDrive::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, true);
}

void BandDrive::render(juce::AudioBuffer<float>& audio, bool bypass)
{
    if (audio.getNumChannels() == 0) return;
    const auto values = audition.playback(*this);
    DriveEngine::Controls controls {};
    controls.count = values.get(count) + 4;
    controls.mix = values.get(mix);
    controls.output = values.get(output);
    for (int j = 0; j < 6; ++j)
    {
        controls.drive[j] = values.get(drive[j]);
        controls.circuit[j] = values.get(circuit[j]);
    }
    for (int j = 0; j < 5; ++j) controls.cutoffs[j] = values.get(splits[j]);
    engine.process(audio, controls, bypass);
}
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::BandDrive>();
}
