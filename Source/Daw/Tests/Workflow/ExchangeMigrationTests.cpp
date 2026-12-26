#include "WorkflowCases.h"
#include <cstdio>

namespace workflow_tests
{
namespace
{
bool writeMidiFixture(const juce::File& file)
{
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(960);
    juce::MidiMessageSequence timing;
    timing.addEvent(juce::MidiMessage::tempoMetaEvent(666667));
    timing.addEvent(juce::MidiMessage::timeSignatureMetaEvent(3, 4));
    midi.addTrack(timing);
    const auto add = [&](const char* name, int channel, int key, double onset) {
        juce::MidiMessageSequence track;
        track.addEvent(juce::MidiMessage::textMetaEvent(3, name));
        track.addEvent(juce::MidiMessage::noteOn(channel, key, static_cast<juce::uint8>(100)), onset);
        track.addEvent(juce::MidiMessage::controllerEvent(channel, 64, 127), onset + 120);
        track.addEvent(juce::MidiMessage::controllerEvent(channel, 64, 0), onset + 360);
        track.addEvent(juce::MidiMessage::noteOff(channel, key), onset + 480);
        midi.addTrack(track);
    };
    add("Lead notes", 1, 64, 3840);
    add("Answer notes", 2, 67, 4800);
    auto stream = file.createOutputStream();
    return stream && midi.writeTo(*stream, 1);
}

bool writeAlignedStem(const juce::File& file, int transient)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate)
                                               .withNumChannels(1).withBitsPerSample(24));
    juce::AudioBuffer<float> samples(1, static_cast<int>(2 * rate));
    samples.clear();
    samples.setSample(0, transient, .5f);
    return writer && writer->writeFromAudioSampleBuffer(samples, 0, samples.getNumSamples());
}
}

int exerciseExchangeMigration(const juce::File& root)
{
    const auto fail = [](const char* check) { std::fprintf(stderr, "Exchange migration: %s\n", check); return 3261; };
    const auto folder = root.getChildFile("Exchange Migration");
    const auto notes = folder.getChildFile("Song.mid");
    if (folder.createDirectory().failed() || !writeMidiFixture(notes)) return fail("write SMF reference");

    auto midi = std::make_unique<Session>();
    midi->setTempo(120);
    if (midi->importMidi(notes, 0).isNotEmpty()) return fail("import SMF");
    const auto midiProject = midi->arrangement();
    if (midiProject.tracks.size() != 2 || midiProject.midiClips.size() != 2 || midiProject.tracks[0].name != "Lead notes" ||
        midiProject.bpm != 120 || midiProject.signature.numerator != 4 || !midiProject.tempoChanges.empty())
        return fail("SMF track names or destination clock");
    const auto& first = *midiProject.midiClips[0].pattern;
    const auto& second = *midiProject.midiClips[1].pattern;
    if (first.notes.size() != 1 || second.notes.size() != 1 || first.controls.size() != 2 || second.controls.size() != 2 ||
        first.notes[0].beat != 4 || first.notes[0].length != .5 || second.notes[0].beat != 5 ||
        second.notes[0].channel != 2 || first.controls[0].beat != 4.125 ||
        !near(midiProject.timing().timeAtQuarter(first.notes[0].beat), 2.0))
        return fail("SMF beat, note length, channel, controller or 120 BPM onset");
    midi->setTempo(90);
    midi->setTimeSignature({3, 4});
    const auto alignedMidi = midi->arrangement();
    const auto alignedTime = alignedMidi.timing().timeAtQuarter(first.notes[0].beat);
    if (!near(alignedTime, 8.0 / 3) || alignedMidi.signature.numerator != 3)
        return fail("manual restoration of MIDI tempo and meter");
    std::fprintf(stderr, "Exchange SMF: note at quarter 4 = 2.000000 s at 120 BPM, %.6f s at restored 90 BPM\n", alignedTime);

    constexpr int firstTransient = 24000, secondTransient = 72000;
    const auto dry = folder.getChildFile("01 Dry.wav"), wet = folder.getChildFile("02 Printed.wav");
    if (!writeAlignedStem(dry, firstTransient) || !writeAlignedStem(wet, secondTransient)) return fail("write aligned WAVs");
    auto audio = std::make_unique<Session>();
    if (audio->importAudio(dry, 0).isNotEmpty() || audio->importAudio(wet, 0).isNotEmpty())
        return fail("import both aligned WAVs at the origin");
    const auto audioProject = audio->arrangement();
    if (audioProject.tracks.size() != 2 || audioProject.clips.size() != 2 || audioProject.clips[0].track != 0 ||
        audioProject.clips[1].track != 1 || audioProject.clips[0].start != 0 || audioProject.clips[1].start != 0 ||
        !near(audioProject.clips[0].duration(), 2) || !near(audioProject.clips[1].duration(), 2))
        return fail("keep equal track origins and leading silence");
    juce::WavAudioFormat wav;
    const auto output = folder.getChildFile("Aligned Mix.wav");
    if (audio->exportWav(output).isNotEmpty()) return fail("render aligned WAVs");
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(output.createInputStream().release(), true));
    juce::AudioBuffer<float> rendered(2, static_cast<int>(2 * rate));
    if (!reader || reader->sampleRate != rate || reader->lengthInSamples < rendered.getNumSamples() ||
        !reader->read(&rendered, 0, rendered.getNumSamples(), 0, true, true))
        return fail("read the rendered alignment reference");
    for (const auto frame : {firstTransient, secondTransient})
        if (std::abs(rendered.getSample(0, frame)) < .15f ||
            std::abs(rendered.getSample(0, frame - 1)) > .01f || std::abs(rendered.getSample(0, frame + 1)) > .01f)
            return fail("render shifted or smeared a 48 kHz transient");
    std::fprintf(stderr, "Exchange WAV: shared zero, 48 kHz transient frames %d and %d, 1.000000 s apart\n",
                 firstTransient, secondTransient);
    return 0;
}
}
