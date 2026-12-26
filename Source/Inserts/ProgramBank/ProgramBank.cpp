#include "ProgramBank.h"

namespace studio
{
juce::PluginDescription ProgramBank::description()
{
    auto info = describe(identifier, name, 0x5072426b);
    info.isInstrument = true;
    info.numInputChannels = 0;
    return info;
}

ProgramBank::ProgramBank() : ParameterEffect(true)
{
    // The dial is one-based. MIDI and JUCE program numbers are zero-based.
    // Incoming MIDI only changes the transient per-channel selection.
    program = amount("program", "Program", 1, 128, 1, 1, "");
    brightness = amount("brightness", "Brightness", 0, 100, 1, 50, "%");
    attack = amount("attack", "Attack", 10, 250, 1, 100, "%");
    release = amount("release", "Release", 10, 200, 1, 100, "%");
    width = amount("width", "Stereo width", 0, 100, 1, 65, "%");
    output = amount("output", "Output", -36, 6, .1f, -3, "dB");
}

int ProgramBank::getCurrentProgram()
{
    return juce::roundToInt(program->get()) - 1;
}

void ProgramBank::setCurrentProgram(int index)
{
    if (juce::isPositiveAndBelow(index, getNumPrograms()))
        program->setValueNotifyingHost(program->convertTo0to1(static_cast<float>(index + 1)));
}

const juce::String ProgramBank::getProgramName(int index)
{
    if (juce::isPositiveAndBelow(index, getNumPrograms()))
        return tr(programBank::programs[static_cast<size_t>(index)].name);
    return {};
}

void ProgramBank::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& events)
{
    juce::ScopedNoDenormals quiet;
    const auto values = audition.playback(*this);
    engine.process(audio, events, {juce::roundToInt(values.get(program)) - 1,
        values.get(brightness) * .02f, values.get(attack) * .01f, values.get(release) * .01f,
        values.get(width) * .01f, juce::Decibels::decibelsToGain(values.get(output))});
    events.clear();
}

void ProgramBank::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& events)
{
    audio.clear();
    events.clear();
    reset();
}
}
