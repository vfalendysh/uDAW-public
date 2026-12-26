#include "WorkflowCases.h"
#include "../../ProjectFiles.h"

namespace workflow_tests
{
int exerciseComputerKeyboard(const juce::File& root)
{
    using studio::MidiProcessorSettings;
    using studio::MidiProcessorSlot;
    const auto folder = root.getChildFile("Computer Keyboard");
    if (folder.createDirectory().failed()) return 3090;

    for (const auto tap : {MidiProcessorSettings::Tap::raw, MidiProcessorSettings::Tap::processed})
    {
        auto session = std::make_unique<Session>();
        if (session->addTrack({}, true) != 0 || session->addTrack({}, true) != 1) return 3091;
        auto track = session->arrangement().tracks.front();
        track.synth = SynthSettings::preset(5);
        track.midiProcessors.tap = tap;
        track.midiProcessors.slots = {{juce::Uuid{}, MidiProcessorSlot::testTransform, {}, false}};
        if (!session->setTrackSettings(0, track)) return 3092;
        RecordRoute route{0, 0, {}, true};
        if (session->record({route}, 0).isEmpty()) return 3093;
        route.computerMidi = true;
        session->setMidiMonitorTracks({track.id}, track.id);
        if (session->record({route}, 0).isNotEmpty()) return 3094;
        juce::AudioBuffer<float> audio(2, 512);
        workflow_tests::tick(*session, audio, 480);
        constexpr std::array chord{48, 52, 55};
        for (const auto pitch : chord)
            session->receiveMidiForTrack(track.id, juce::MidiMessage::noteOn(1, pitch, static_cast<juce::uint8>(94)));
        float livePeak = 0.f;
        for (int block = 0; block < 20; ++block)
        {
            workflow_tests::tick(*session, audio, 480);
            livePeak = std::max(livePeak, audio.getMagnitude(0, 480));
        }
        for (const auto pitch : chord)
            session->receiveMidiForTrack(track.id, juce::MidiMessage::noteOff(1, pitch));
        for (int block = 0; block < 6; ++block) workflow_tests::tick(*session, audio, 480);
        std::vector<int> recorded;
        if (livePeak <= 0.001f || session->finishRecording(recorded).isNotEmpty() || recorded != std::vector{0}) return 3095;
        const auto state = session->arrangement();
        if (state.midiClips.size() != 1 || state.midiClips.front().track != track.id ||
            !state.midiClips.front().pattern || state.midiClips.front().pattern->notes.size() != chord.size()) return 3096;
        const auto& take = state.midiClips.front().pattern->notes;
        const bool processed = tap == MidiProcessorSettings::Tap::processed;
        for (size_t i = 0; i < chord.size(); ++i)
            if (take[i].key != chord[i] + (processed ? 12 : 0) || take[i].velocity != 94 ||
                take[i].processed != processed || !near(take[i].beat, take[0].beat) || take[i].length <= 0.25)
                return 3097;
        if (!session->undo() || !session->arrangement().midiClips.empty() || !session->redo() ||
            session->arrangement().midiClips.size() != 1)
            return 3098;

        const auto output = folder.getChildFile(processed ? "Processed" : "Raw");
        const auto project = output.getChildFile(studio::projectFiles::manifest);
        if (session->saveProject(project).isNotEmpty()) return 3099;
        auto reopened = std::make_unique<Session>();
        if (reopened->openProject(project).isNotEmpty()) return 3100;
        const auto restored = reopened->arrangement();
        if (restored.tracks.size() != 2 || !restored.tracks.front().midiInput.isEmpty() || restored.midiClips.size() != 1 ||
            restored.midiClips.front().pattern->notes.size() != chord.size())
            return 3101;
        for (size_t i = 0; i < chord.size(); ++i)
        {
            const auto& original = take[i];
            const auto& loaded = restored.midiClips.front().pattern->notes[i];
            if (loaded.key != original.key || loaded.velocity != original.velocity || loaded.processed != original.processed ||
                !near(loaded.beat, original.beat) || !near(loaded.length, original.length))
                return 3102;
        }
        if (!reopened->undo() || !reopened->arrangement().midiClips.empty() || !reopened->redo())
            return 3103;

        reopened->seek(0);
        reopened->togglePlayback();
        float playbackPeak = 0.f;
        for (int block = 0; block < 40; ++block)
        {
            workflow_tests::tick(*reopened, audio, 480);
            playbackPeak = std::max(playbackPeak, audio.getMagnitude(0, 480));
        }
        if (playbackPeak <= 0.001f) return 3104;
        reopened->togglePlayback();
        const auto midi = output.getChildFile("Chord.mid");
        const auto wave = output.getChildFile("Chord.wav");
        if (reopened->exportMidi(midi, {}, track.id).isNotEmpty() || reopened->exportWav(wave).isNotEmpty()) return 3105;
        juce::MidiFile exported;
        auto input = midi.createInputStream();
        if (!input || !exported.readFrom(*input)) return 3106;
        std::vector<int> pitches;
        for (int lane = 0; lane < exported.getNumTracks(); ++lane)
            for (const auto* event : *exported.getTrack(lane))
                if (event->message.isNoteOn()) pitches.push_back(event->message.getNoteNumber());
        std::sort(pitches.begin(), pitches.end());
        if (pitches != std::vector{60, 64, 67}) return 3107;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(wave));
        juce::AudioBuffer<float> rendered(2, 8192);
        if (!reader || reader->lengthInSamples == 0 ||
            !reader->read(&rendered, 0, rendered.getNumSamples(), 0, true, true) ||
            rendered.getMagnitude(0, rendered.getNumSamples()) <= 0.001f)
            return 3108;
    }
    return 0;
}
}
