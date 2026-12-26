#include <juce_audio_formats/juce_audio_formats.h>
#include "VocalSlicer.h"
#include "../DeviceEditorChecks.h"
#include <cmath>

namespace
{
using studio::vocalSlicer::Processor;
constexpr int rate = 48000;
// The regular 40 s fixture exceeds the legacy JSON budget. The extended
// check exercises a full five-minute stereo take through the same drop path.
const int sliceFrames = juce::SystemStats::getEnvironmentVariable("UDAW_VOCAL_SLICER_LONG_TEST", {}) == "1"
    ? 1800000 : 240000;

bool writeFixture(const juce::File& file)
{
    juce::WavAudioFormat format;
    auto stream = std::unique_ptr<juce::OutputStream>(file.createOutputStream());
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions{}
        .withSampleRate(rate).withNumChannels(2).withBitsPerSample(24));
    if (!writer) return false;

    juce::AudioBuffer<float> audio(2, Processor::sliceCount * sliceFrames);
    for (int frame = 0; frame < audio.getNumSamples(); ++frame)
    {
        const int slice = frame / sliceFrames;
        const auto time = static_cast<float>(frame % sliceFrames) / rate;
        const auto phase = juce::MathConstants<float>::twoPi * time;
        const auto value = (0.10f + 0.035f * slice) * (std::sin((190.0f + slice * 25) * phase) +
                                                      0.25f * std::sin(920.0f * phase));
        audio.setSample(0, frame, value);
        audio.setSample(1, frame, 0.65f * value);
    }
    return writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
}

juce::AudioBuffer<float> play(Processor& processor, int note)
{
    constexpr int offset = 37;
    processor.reset();
    juce::AudioBuffer<float> audio(2, 512);
    audio.clear();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.9f), offset);
    processor.processBlock(audio, midi);
    return audio;
}

bool verifyAudition()
{
    constexpr int frames = 1024;
    Processor processor, reference;
    processor.prepareToPlay(rate, frames);
    reference.prepareToPlay(rate, frames);
    juce::AudioBuffer<float> actual(2, frames), expected(2, frames);
    juce::MidiBuffer midi, referenceMidi;
    const auto note = juce::MidiMessage::noteOn(1, Processor::firstSliceNote, 0.8f);
    midi.addEvent(note, 0);
    referenceMidi.addEvent(note, 0);
    const auto process = [&] {
        processor.processBlock(actual, midi);
        reference.processBlock(expected, referenceMidi);
    };
    const auto matchesMidiOnly = [&] {
        return actual.getMagnitude(0, frames - 256, 256) > 0.001f &&
               std::memcmp(actual.getReadPointer(0, frames - 256),
                           expected.getReadPointer(0, frames - 256), 256 * sizeof(float)) == 0 &&
               std::memcmp(actual.getReadPointer(1, frames - 256),
                           expected.getReadPointer(1, frames - 256), 256 * sizeof(float)) == 0;
    };

    auto editor = std::unique_ptr<juce::AudioProcessorEditor>(processor.createEditor());
    processor.auditionSlice(1);
    process();
    if (matchesMidiOnly()) return false;

    processor.auditionSlice(1);
    process();
    if (!matchesMidiOnly()) return false;

    processor.auditionSlice(2);
    process();
    if (matchesMidiOnly()) return false;

    editor.reset();
    process();
    return matchesMidiOnly();
}

int verifySampleAndMidi(const juce::File& hostedFixture)
{
    Processor original;
    Processor recalled;
    original.prepareToPlay(rate, 512);
    recalled.prepareToPlay(rate, 512);
    constexpr int firstNote = Processor::firstSliceNote;
    const auto factory = play(original, firstNote);
    if (factory.getMagnitude(0, 0, 512) < 0.001f || original.getNumPrograms() < 2) return 200;
    original.setCurrentProgram(1);
    juce::MemoryBlock preset;
    original.getStateInformation(preset);
    recalled.setStateInformation(preset.getData(), static_cast<int>(preset.getSize()));
    if (recalled.getCurrentProgram() != 1 || recalled.getSample()->name != original.getProgramName(1) ||
        play(recalled, firstNote).getMagnitude(0, 0, 512) < 0.001f) return 200;

    Processor::FactoryPreview preview;
    const auto prior = recalled.getSample();
    auto* pitch = recalled.parameters.getParameter("pitch");
    pitch->setValueNotifyingHost(0.75f);
    recalled.previewFactory(preview, 0);
    recalled.previewFactory(preview, 1);
    recalled.cancelFactoryPreview(preview);
    if (recalled.getSample() != prior || std::abs(pitch->getValue() - 0.75f) > 0.001f) return 216;

    auto* level = recalled.parameters.getParameter("level");
    const auto factoryPitch = pitch->getDefaultValue();
    for (const auto previewAgain : {false, true})
    {
        pitch->setValueNotifyingHost(0.75f);
        level->setValueNotifyingHost(0.45f);
        recalled.previewFactory(preview, 0);
        pitch->setValueNotifyingHost(0.25f);
        pitch->setValueNotifyingHost(factoryPitch);
        if (previewAgain) recalled.previewFactory(preview, 1);
        recalled.cancelFactoryPreview(preview);
        if (recalled.getSample() != prior || pitch->getValue() != factoryPitch ||
            std::abs(level->getValue() - 0.45f) > 0.002f) return 218;
    }

    for (const auto previewAgain : {false, true})
    {
        recalled.previewFactory(preview, 0);
        recalled.setStateInformation(preset.getData(), static_cast<int>(preset.getSize()));
        const auto hostSample = recalled.getSample();
        pitch->setValueNotifyingHost(0.25f);
        if (previewAgain) recalled.previewFactory(preview, 1);
        recalled.cancelFactoryPreview(preview);
        if (recalled.getSample() != hostSample || std::abs(pitch->getValue() - 0.25f) > 0.001f) return 217;
    }

    const juce::TemporaryFile sampleFile(".wav");
    if (!writeFixture(sampleFile.getFile())) return 201;
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(original.createEditor());
        auto* drop = dynamic_cast<juce::FileDragAndDropTarget*>(editor.get());
        const juce::StringArray paths {sampleFile.getFile().getFullPathName()};
        if (!drop || !drop->isInterestedInFileDrag(paths)) return 201;
        drop->filesDropped(paths, 0, 0);
        for (int i = 0; i < 1000 && original.getSample()->factory != -1; ++i)
        {
            juce::Thread::sleep(10);
            juce::Timer::callPendingTimersSynchronously();
        }
    }
    const auto sample = original.getSample();
    if (!sample || sample->sampleRate != rate || sample->audio.getNumChannels() != 2 ||
        sample->audio.getNumSamples() != Processor::sliceCount * sliceFrames) return 202;

    if (sample->audio.getMagnitude(1, sample->audio.getNumSamples() - 512, 512) < 0.01f) return 202;
    original.setBoundary(1, 1600);
    if (original.getSample()->boundaries[1] != 1600) return 203;
    auto* formant = original.parameters.getParameter("formant");
    if (!formant) return 204;
    formant->setValueNotifyingHost(formant->convertTo0to1(4.0f));
    const auto first = play(original, firstNote);
    const auto second = play(original, firstNote + 1);
    if (first.getMagnitude(0, 0, 37) > 1e-7f || first.getMagnitude(0, 37, 475) < 0.001f ||
        second.getMagnitude(0, 37, 475) < 0.001f) return 205;
    float difference = 0.0f;
    for (int frame = 0; frame < 512; ++frame)
        difference += std::abs(first.getSample(0, frame) - second.getSample(0, frame));
    if (difference < 0.1f) return 206;

    juce::MemoryBlock state;
    original.getStateInformation(state);
    if (state.isEmpty() || !sampleFile.getFile().deleteFile()) return 207;
    if (hostedFixture != juce::File{})
    {
        // The VST3 host's state envelope supplies the processor bytes to its component.
        juce::XmlElement vst3("VST3PluginState");
        vst3.createNewChildElement("IComponent")->addTextElement(state.toBase64Encoding());
        juce::MemoryBlock wrapper;
        juce::AudioProcessor::copyXmlToBinary(vst3, wrapper);
        if (!hostedFixture.replaceWithData(wrapper.getData(), wrapper.getSize())) return 207;
    }
    recalled.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    const auto restored = recalled.getSample();
    if (!restored || restored->name != sample->name || restored->boundaries != original.getSample()->boundaries ||
        std::abs(recalled.parameters.getRawParameterValue("formant")->load() - 4.0f) > 0.01f) return 208;
    if (restored->audio.getNumSamples() != sample->audio.getNumSamples() ||
        restored->audio.getNumChannels() != sample->audio.getNumChannels()) return 208;
    for (int channel = 0; channel < 2; ++channel)
        if (std::memcmp(restored->audio.getReadPointer(channel), sample->audio.getReadPointer(channel),
                        static_cast<size_t>(sample->audio.getNumSamples()) * sizeof(float)) != 0) return 208;
    const auto replay = play(recalled, firstNote + 1);
    for (int channel = 0; channel < 2; ++channel)
        for (int frame = 0; frame < 512; ++frame)
            if (!std::isfinite(replay.getSample(channel, frame)) ||
                std::abs(replay.getSample(channel, frame) - second.getSample(channel, frame)) > 1e-5f) return 209;

    const juce::TemporaryFile midiFile(".mid");
    if (!recalled.writeMidiPattern(midiFile.getFile())) return 210;
    const auto stream = midiFile.getFile().createInputStream();
    juce::MidiFile midi;
    if (!stream || !midi.readFrom(*stream) || midi.getNumTracks() == 0) return 211;
    std::array<int, Processor::sliceCount> notes {};
    for (int index = 0; index < midi.getNumTracks(); ++index)
        for (const auto* event : *midi.getTrack(index))
            if (event->message.isNoteOn())
            {
                const auto slice = event->message.getNoteNumber() - firstNote;
                if (!juce::isPositiveAndBelow(slice, Processor::sliceCount) || !event->noteOffObject) return 212;
                ++notes[static_cast<size_t>(slice)];
            }
    return std::all_of(notes.begin(), notes.end(), [](int count) { return count > 0; }) ? 0 : 213;
}
}

int main(int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juce;
    if (argc > 1)
    {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
        Processor processor;
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        if (!editor) return 214;
        auto stream = file.createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream))
            return 214;
    }
    if (!verifyAudition())
    {
        std::fprintf(stderr, "Vocal Slicer audition check failed\n");
        return 215;
    }
    const auto fixturePath = juce::SystemStats::getEnvironmentVariable("UDAW_VOCAL_SLICER_TEST_STATE", {});
    const auto fixture = fixturePath.isNotEmpty() ? juce::File(fixturePath) : juce::File{};
    if (const auto result = verifySampleAndMidi(fixture))
    {
        std::fprintf(stderr, "Vocal Slicer sample and MIDI check failed (%d)\n", result);
        return result;
    }
    return studio::deviceChecks::verifyEditor(argc > 1 ? argv[1] : nullptr,
                                             std::make_unique<Processor>()) ? 0 : 214;
}
