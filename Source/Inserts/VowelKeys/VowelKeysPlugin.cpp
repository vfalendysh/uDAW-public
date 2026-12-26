#include "VowelKeys.h"
#include "../../Shared/Ui/PluginAbout.h"

namespace studio::vowel
{
VowelKeys::VowelKeys() : ParameterEffect(true)
{
    const auto add = [this](size_t index, const juce::String& id, const juce::String& name, float lo, float hi,
                            float step, const char* units, float skew = 1) {
        knobs[index] = amount(id, name, lo, hi, step, catalog.front().sound[index], units, skew);
    };
    add(vowelShape, "vowel", "Morph", 0, 4, .01f, "");
    add(formant, "formant", "Formants", -12, 12, .1f, "st");
    add(breath, "breath", "Breath", 0, 100, 1, "%");
    add(clarity, "clarity", "Clarity", 0, 100, 1, "%");
    add(unison, "unison", "Unison", 1, 10, 1, "");
    add(detune, "detune", "Detune", 0, 45, 1, "cents");
    add(spread, "spread", "Spread", 0, 100, 1, "%");
    add(glide, "glide", "Glide", 0, 1500, 1, "ms", .42f);
    add(attack, "attack", "Attack", 1, 3000, 1, "ms", .36f);
    add(decay, "decay", "Decay", 5, 3000, 1, "ms", .42f);
    add(sustain, "sustain", "Sustain", 0, 100, 1, "%");
    add(release, "release", "Release", 12, 4000, 1, "ms", .42f);
    add(vibrato, "vibrato", "Vibrato", 0, 100, 1, "cents");
    add(speed, "speed", "Rate", 1, 12, .1f, "Hz");
    add(velocity, "velocity", "Velocity", 0, 100, 1, "%");
    add(output, "output", "Output", -24, 6, .1f, "dB");

    for (size_t i = 0; i < formantCount; ++i)
    {
        const auto number = juce::String(static_cast<int>(i + 1));
        add(firstBandwidth + i, "formant-bandwidth-" + number, trf("Formant {0} bandwidth", {number}),
            bandwidthRange.minimum, bandwidthRange.maximum, 1, "%");
    }
    for (size_t i = 0; i < formantCount; ++i)
    {
        const auto number = juce::String(static_cast<int>(i + 1));
        add(firstLevel + i, "formant-level-" + number, trf("Formant {0} level", {number}),
            levelRange.minimum, levelRange.maximum, 1, "%");
    }
    add(directSource, "direct-source", "Direct source", sourceRange.minimum, sourceRange.maximum, 1, "%");
}

void VowelKeys::fillInPluginDescription(juce::PluginDescription& info) const
{
    info = describe("udaw.vowel-keys", "Vowel Keys", 0x56774b79);
    info.isInstrument = true;
    info.numInputChannels = 0;
}

bool VowelKeys::isBusesLayoutSupported(const BusesLayout& layout) const
{
    const auto out = layout.getMainOutputChannelSet();
    return layout.inputBuses.isEmpty() && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void VowelKeys::prepareToPlay(double sampleRate, int)
{
    keyboard.reset();
    engine.prepare(sampleRate);
}

void VowelKeys::reset()
{
    keyboard.reset();
    engine.reset();
}

void VowelKeys::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals guard;
    if (!isNonRealtime() && audio.getNumSamples() > 0)
        keyboard.processNextMidiBuffer(midi, 0, audio.getNumSamples(), true);
    const auto values = audition.playback(*this);
    Patch current {};
    for (size_t i = 0; i < knobs.size(); ++i) current[i] = values.get(knobs[i]);
    engine.render(audio, midi, current);
    midi.clear();
}

void VowelKeys::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    reset();
    audio.clear();
    midi.clear();
}

void VowelKeys::getStateInformation(juce::MemoryBlock& state)
{
    juce::MemoryOutputStream stream(state, false);
    stream.writeInt(stateVersion);
    writeParameters(stream);
}

void VowelKeys::setStateInformation(const void* data, int size)
{
    if (!data || size < static_cast<int>(sizeof(int32_t))) return;
    juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
    const auto version = stream.readInt();
    if (const auto patch = readValues(stream, version))
        for (size_t i = 0; i < knobs.size(); ++i)
            getParameters()[static_cast<int>(i)]->setValueNotifyingHost((*patch)[i]);
}

Patch VowelKeys::normalized(size_t index) const
{
    Patch result {};
    for (size_t i = 0; i < knobs.size(); ++i) result[i] = knobs[i]->convertTo0to1(catalog[index].sound[i]);
    return result;
}

int VowelKeys::getCurrentProgram()
{
    for (size_t index = 0; index < catalog.size(); ++index)
    {
        const auto sound = normalized(index);
        bool matches = true;
        for (size_t i = 0; i < knobs.size(); ++i)
            if (std::abs(sound[i] - knobs[i]->convertTo0to1(knobs[i]->get())) > .00001f) { matches = false; break; }
        if (matches) return static_cast<int>(index);
    }
    return 0;
}

void VowelKeys::setCurrentProgram(int index)
{
    if (index < 0 || index >= getNumPrograms()) return;
    const auto sound = normalized(static_cast<size_t>(index));
    for (size_t i = 0; i < knobs.size(); ++i)
        if (knobs[i]->convertTo0to1(knobs[i]->get()) != sound[i]) knobs[i]->setValueNotifyingHost(sound[i]);
}

const juce::String VowelKeys::getProgramName(int index)
{
    return index >= 0 && index < getNumPrograms() ? tr(catalog[index].name) : juce::String{};
}
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new studio::ExternalPlugin<studio::vowel::VowelKeys>();
}
