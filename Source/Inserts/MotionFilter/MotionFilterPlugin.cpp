#include "MotionFilter.h"
#include "../../Shared/Ui/PluginAbout.h"

namespace studio
{
MotionFilter::MotionFilter()
{
    // ParameterEffect already owns the main stereo pair. Add a single optional key.
    const auto added = addBus(true);
    jassert(added);
    juce::ignoreUnused(added);

    sweep = amount("sweep", "Sweep", -100, 100, .1f, 0, "%");
    depth = amount("depth", "Depth", -100, 100, .1f, 65, "%");
    resonance = amount("resonance", "Resonance", .5f, 2, .01f, .71f, "Q");
    sensitivity = amount("sensitivity", "Sensitivity", -24, 36, .1f, 6, "dB");
    attack = amount("attack", "Attack", 1, 250, 1, 8, "ms", .4f);
    release = amount("release", "Release", 10, 2000, 1, 160, "ms", .4f);
    tempo = amount("tempo", "Stopped BPM", 25, 300, 1, 120, "BPM");
    mix = amount("mix", "Mix", 0, 100, 1, 100, "%");
    source = options("source", "Motion source", {"Manual", "Tempo", "Input", "Key"});
    cycle = options("cycle", "Cycle in beats", {"1/4", "1/2", "1", "2", "4", "8"}, 2);
}

bool MotionFilter::canApplyBusCountChange(bool input, bool adding, BusProperties& bus)
{
    if (!adding || !canAddBus(input)) return false;
    bus = {"Sidechain", juce::AudioChannelSet::stereo(), false};
    return true;
}

bool MotionFilter::isBusesLayoutSupported(const BusesLayout& layout) const
{
    if (layout.inputBuses.size() != 2 || layout.outputBuses.size() != 1) return false;
    const auto valid = [](const auto& set) {
        return set == juce::AudioChannelSet::mono() || set == juce::AudioChannelSet::stereo();
    };
    const auto& main = layout.inputBuses[0];
    const auto& key = layout.inputBuses[1];
    return valid(main) && main == layout.outputBuses[0] && (key.isDisabled() || valid(key));
}

void MotionFilter::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.motion-filter", "Motion Filter", 0x4d744674);
}

void MotionFilter::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, false);
}

void MotionFilter::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer&)
{
    render(audio, true);
}

void MotionFilter::render(juce::AudioBuffer<float>& audio, bool bypass)
{
    const auto channels = getMainBusNumInputChannels();
    if (channels <= 0 || audio.getNumChannels() < channels) return;
    const auto keys = std::min(getChannelCountOfBus(true, 1), audio.getNumChannels() - channels);
    const auto values = audition.playback(*this);
    constexpr std::array beats {.25, .5, 1., 2., 4., 8.};
    auto bpm = static_cast<double>(values.get(tempo));
    juce::Optional<double> ppq;
    if (const auto* playhead = getPlayHead())
        if (const auto position = playhead->getPosition(); position && position->getIsPlaying())
        {
            if (const auto speed = position->getBpm(); speed && std::isfinite(*speed))
                bpm = std::clamp(*speed, 20., 400.);
            if (const auto beat = position->getPpqPosition(); beat && std::isfinite(*beat))
                ppq = *beat;
        }
    engine.process(audio, channels, keys,
                   {values.get(sweep), values.get(depth), values.get(resonance), values.get(sensitivity),
                    values.get(attack), values.get(release), values.get(mix), values.get(source),
                    beats[static_cast<size_t>(values.get(cycle))], bpm}, ppq, bypass);
}
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::MotionFilter>();
}
