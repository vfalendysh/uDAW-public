#include "WorkflowCases.h"
#include "../../Session.h"
#include "../../MidiInputClock.h"
#include "../../Mixer.h"

namespace workflow_tests
{
int exerciseRecordingVersions(const juce::File& root)
{
    auto session = std::make_unique<Session>();
    auto& studio = *session;
    if (studio.addTrack() != 0 || studio.addTrack() != 1) return 1990;
    auto source = std::make_shared<AudioSource>();
    source->name = "Original";
    source->rate = rate;
    source->samples.setSize(1, 4800);
    juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), 0.4f, 4800);
    Session::buildPeaks(*source);
    int inserted = -1;
    for (const auto start : {0.0, 0.1, 0.2})
        if (studio.pasteClip({source, 0, 0, 0.1}, 0, start, inserted).isNotEmpty()) return 1990;
    if (studio.pasteClip({source, 0, 0, 0.1, 0.5f}, 1, 0.1, inserted).isNotEmpty()) return 1990;

    auto input = std::make_shared<TestInput>();
    input->level = 0.1f;
    const std::vector<RecordRoute> routes {{0, 0, input}};
    studio.setMonitoring(routes);
    juce::AudioBuffer<float> output(2, 480);
    const auto record = [&](double start, int blocks, bool checkMonitor = false) {
        studio.seek(start);
        if (studio.record(routes, 0).isNotEmpty()) return false;
        for (int i = 0; i < blocks; ++i)
        {
            tick(studio, output, 480);
            if (checkMonitor && i == 8 && !near(output.getSample(0, 240), 0.3, 0.002)) return false;
        }
        studio.requestRecordingStop();
        tick(studio, output, 480);
        std::vector<int> tracks;
        return studio.finishRecording(tracks).isEmpty() && tracks == std::vector{0};
    };
    if (!record(0.05, 20, true)) return 1991;
    const auto first = studio.arrangement();
    const auto id = first.tracks.front().id;
    const auto& takes = first.trackAlternatives.at(id);
    const auto& main = first.clips;
    if (takes.activeName != "Take 2" || takes.recordingTakeCount() != 2 || takes.stored.front().name != "Take 1" ||
        takes.stored.front().content->audio.size() != 3 || main.size() != 4 ||
        !near(main[0].start, 0) || !near(main[0].end(), 0.05) ||
        !near(main[1].start, 0.25) || !near(main[1].end(), 0.30) ||
        !near(main.back().start, 0.05) || !near(main.back().end(), 0.25))
        return 1992;
    if (!record(0.12, 3) || !studio.undo() || studio.arrangement().trackAlternatives.at(id).activeName != "Take 2" ||
        !studio.redo() || studio.arrangement().trackAlternatives.at(id).activeName != "Take 3")
        return 1993;
    for (int pass = 0; pass < 6; ++pass)
        if (!record(0.13, 1)) return 1993;

    const auto file = root.getChildFile("Recording versions").getChildFile("Project.udaw");
    auto reopened = std::make_unique<Session>();
    if (studio.saveProject(file).isNotEmpty() || reopened->openProject(file).isNotEmpty()) return 1994;
    const auto restored = reopened->arrangement();
    if (restored.trackAlternatives.at(id).recordingTakeCount() != 9 ||
        restored.trackAlternatives.at(id).activeName != "Take 9" ||
        reopened->chooseTrackAlternative(id, 0).isNotEmpty()) return 1994;
    const auto original = reopened->arrangement();
    const auto originalClips = std::count_if(original.clips.begin(), original.clips.end(), [](const Clip& clip) {
        return clip.track == 0 && clip.source->name == "Original" && near(clip.end() - clip.start, 0.1);
    });
    if (originalClips != 3 || original.trackAlternatives.at(id).activeName != "Take 1" ||
        reopened->chooseTrackAlternative(id, 0).isNotEmpty() ||
        reopened->arrangement().trackAlternatives.at(id).activeName != "Take 9")
        return 1994;
    const auto row = reopened->addTrack({}, true);
    if (row < 0) return 1995;
    auto instrument = reopened->arrangement().tracks[static_cast<size_t>(row)];
    instrument.midiInput = "Take test keyboard";
    MidiPattern phrase;
    phrase.beats = 2;
    phrase.notes = {{0, 0.2, 56, 100, 1}, {1.5, 0.2, 57, 100, 1}};
    MidiClip previous {juce::Uuid{}, instrument.id, "Original MIDI", 0, 2,
                       std::make_shared<const MidiPattern>(std::move(phrase))};
    if (!reopened->setTrackSettings(row, instrument) || !reopened->putMidiClip(previous)) return 1995;
    reopened->seek(0.25);
    if (reopened->record({{row, 0, {}, true}}, 0).isNotEmpty()) return 1995;
    reopened->playInstrumentPad(instrument.id, juce::MidiMessage::noteOn(1, 65, static_cast<juce::uint8>(96)));
    for (int i = 0; i < 20; ++i) tick(*reopened, output, 480);
    reopened->playInstrumentPad(instrument.id, juce::MidiMessage::noteOff(1, 65));
    reopened->requestRecordingStop();
    tick(*reopened, output, 480);
    std::vector<int> rows;
    if (reopened->finishRecording(rows).isNotEmpty() || rows != std::vector{row}) return 1995;
    const auto midi = reopened->arrangement();
    if (midi.trackAlternatives.at(instrument.id).recordingTakeCount() != 2 || midi.midiClips.size() != 3 ||
        midi.midiClips.back().compSource || midi.midiClips.back().pattern->notes.front().key != 65 ||
        reopened->chooseTrackAlternative(instrument.id, 0).isNotEmpty() ||
        *reopened->arrangement().midiClips.front().pattern != *previous.pattern)
        return 1995;
    return 0;
}

int exerciseMidiPunch()
{
    auto session = std::make_unique<Session>();
    session->setTempo(120);
    if (session->addTrack("Punch instrument", true) != 0) return 2030;
    auto instrument = session->arrangement().tracks.front();
    instrument.midiInput = "Punch test keyboard";
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 2;
    pattern->notes = {{0.05, 0.15, 55, 100, 1}, {0.52, 0.7, 56, 100, 1}, {1.65, 0.2, 57, 100, 1}};
    const MidiClip old {juce::Uuid{}, instrument.id, "Before punch", 0, 2, pattern};
    if (!session->setTrackSettings(0, instrument) || !session->putMidiClip(old)) return 2030;
    session->setRange({0.25, 0.75});
    session->setPunchEnabled(true);
    const std::vector<RecordRoute> routes {{0, 0, {}, true}};
    if (!session->setClipEditLocks({}, {old.id}, EditLock::position) || session->record(routes, 0).isEmpty() ||
        session->hasRecording() || !session->setClipEditLocks({}, {old.id}, EditLock::none) ||
        session->record(routes, 0).isNotEmpty()) return 2031;

    juce::AudioBuffer<float> output(2, 480);
    for (int block = 0; block < 10; ++block) tick(*session, output, 480);
    if (output.getMagnitude(0, 0, 480) > 0.00001f) return 2032;
    session->playInstrumentPad(instrument.id, juce::MidiMessage::noteOn(1, 65, static_cast<juce::uint8>(96)));
    for (int block = 0; block < 25; ++block) tick(*session, output, 480);
    session->playInstrumentPad(instrument.id, juce::MidiMessage::noteOff(1, 65));
    for (int block = 0; block < 17; ++block) tick(*session, output, 480);
    std::vector<int> recorded;
    if (session->finishRecording(recorded).isNotEmpty() || recorded != std::vector{0}) return 2033;

    const auto after = session->arrangement();
    if (after.midiClips.size() != 3 || after.trackAlternatives.contains(instrument.id)) return 2034;
    std::vector<int> keys;
    for (const auto& clip : after.midiClips)
    {
        if (clip.takeLane != 0 || clip.pattern->notes.size() != 1) return 2034;
        keys.push_back(clip.pattern->notes.front().key);
    }
    if (keys != std::vector{55, 57, 65} ||
        !near(after.midiClips[0].end(), 0.5) || !near(after.midiClips[1].beat, 1.5) ||
        !near(after.midiClips[2].beat, 0.5) || !near(after.midiClips[2].end(), 1.5) ||
        !session->undo()) return 2034;
    const auto undone = session->arrangement();
    return undone.midiClips.size() == 1 && *undone.midiClips.front().pattern == *old.pattern ? 0 : 2035;
}

int exerciseRecordingPreviews()
{
    Session studio;
    studio.setTempo(120);
    if (studio.addTrack("Preview input") != 0 || studio.addTrack({}, true) != 1) return 1260;
    auto instrument = studio.arrangement().tracks[1];
    instrument.midiInput = "preview keyboard";
    if (!studio.setTrackSettings(1, instrument)) return 1260;
    const auto input = std::make_shared<TestInput>();
    const std::vector<RecordRoute> routes{{0, 0, input}, {1, 0, {}, true}};
    juce::AudioBuffer<float> output(2, 4800);
    Session::RecordingPreviews previews;
    const auto getPreviews = [&] { studio.publishedMeterLevels(&previews); };
    studio.setRange({1, 1.125});
    studio.setPunchEnabled(true);
    const auto revision = studio.revision();
    if (studio.record(routes, 1).isNotEmpty()) return 1261;
    getPreviews();
    if (previews.count != 0) return 1261;
    for (int block = 0; block < 20; ++block) tick(studio, output, 4800);
    getPreviews();
    if (previews.count != 0) return 1262;
    tick(studio, output, 1200);
    getPreviews();
    if (previews.count != 2 || previews.tracks[0].track != 0 || previews.tracks[1].track != 1 ||
        previews.tracks[0].midi || !previews.tracks[1].midi || !near(previews.tracks[0].peak, 0.25f) ||
        previews.tracks[0].firstLane != 0 || previews.tracks[1].firstLane != 0 ||
        !near(previews.tracks[0].first.start, 1) || !near(previews.tracks[0].first.end, 1.025) ||
        !near(previews.tracks[1].first.start, 1) || !near(previews.tracks[1].first.end, 1.025))
        return 1263;
    studio.receiveMidi(instrument.midiInput, juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)));
    tick(studio, output, 1200);
    studio.receiveMidi(instrument.midiInput, juce::MidiMessage::noteOff(1, 60));
    tick(studio, output, 1200);
    getPreviews();
    if (previews.count != 2 || !near(previews.tracks[0].first.end, 1.075) ||
        !near(previews.tracks[1].first.end, 1.075) || studio.revision() != revision ||
        !studio.arrangement().clips.empty() || !studio.arrangement().midiClips.empty())
        return 1264;
    studio.requestRecordingStop();
    tick(studio, output, 1200);
    std::vector<int> tracks;
    if (studio.finishRecording(tracks).isNotEmpty() || tracks != std::vector<int>{0, 1}) return 1265;
    getPreviews();
    if (previews.count != 0) return 1265;
    studio.setPunchEnabled(false);
    studio.setLoopEnabled(true);
    studio.setRange({2, 2.05});
    if (studio.record({routes[1]}, 0).isNotEmpty()) return 1266;
    tick(studio, output, 1200);
    studio.receiveMidi(instrument.midiInput, juce::MidiMessage::noteOn(1, 62, static_cast<juce::uint8>(100)));
    tick(studio, output, 2400);
    getPreviews();
    if (previews.count != 1 || previews.tracks[0].firstLane != 1 || previews.tracks[0].completePasses != 0 ||
        !near(previews.tracks[0].first.start, 2) || !near(previews.tracks[0].first.end, 2.05) ||
        !near(previews.tracks[0].tail.start, 2) || !near(previews.tracks[0].tail.end, 2.025))
        return 1267;
    return 0;
}

int exerciseMidiRecordingEdges()
{
    {
        auto live = std::make_unique<Session>();
        live->setTempo(120);
        live->addTrack("Keyboard", true);
        auto keyboard = live->arrangement().tracks.front();
        keyboard.midiInput = "Swing test input";
        if (!live->setTrackSettings(0, keyboard)) return 1410;
        const auto track = keyboard.id;
        auto section = TempoChange::inherited(1);
        section.overrides.swing = 75;
        if (!live->setTempoChange(1, section)) return 1410;
        live->seek(0.1875);
        if (live->record({{0, 0, {}, true}}, 0).isNotEmpty()) return 1410;
        juce::AudioBuffer<float> audio(2, 9000);
        tick(*live, audio, 9000);
        live->playInstrumentPad(track, juce::MidiMessage::noteOn(2, 62, static_cast<juce::uint8>(96)));
        tick(*live, audio, 1500);
        live->playInstrumentPad(track, juce::MidiMessage::pitchWheel(2, 9000));
        tick(*live, audio, 1500);
        live->playInstrumentPad(track, juce::MidiMessage::noteOff(2, 62));
        tick(*live, audio, 1500);
        int recorded = -1;
        if (live->finishRecording(recorded).isNotEmpty() || recorded != 0) return 1410;
        const auto project = live->arrangement();
        const auto& clip = project.midiClips.front();
        const auto timing = project.timing();
        const auto seconds = [&](double offset) { return timing.midiTimeAtQuarter(clip.beat + offset); };
        if (clip.pattern->notes.size() != 1 || clip.pattern->controls.size() != 1) return 1410;
        const auto& note = clip.pattern->notes.front();
        if (!near(seconds(0), 0.1875) || !near(seconds(note.beat), 0.375) ||
            !near(seconds(clip.pattern->controls.front().beat), 0.40625) ||
            !near(seconds(note.beat + note.length), 0.4375) || !near(seconds(clip.length), 0.46875)) return 1410;
    }
    Session studio;
    studio.setTempo(120);
    if (studio.addTrack({}, true) != 0)
        return 622;
    auto track = studio.arrangement().tracks.front();
    track.midiInput = "test keyboard";
    track.midiInputName = "Test Keyboard";
    if (!studio.setTrackSettings(0, track) || studio.record({{0, 0, {}, true}}, 0).isNotEmpty())
        return 623;
    juce::AudioBuffer<float> output(2, 4800);
    const auto callback = juce::Time::getMillisecondCounterHiRes() * 0.001;
    tick(studio, output, 4800);
    MidiInputClock clock;
    const auto hostTime = [&](double packet, double receipt) {
        return clock.toHostTime(track.midiInput, packet, receipt);
    };
    if (!near(hostTime(callback - 0.016, callback), callback)) return 1245;
    // The driver timestamps both packets before the audio callback boundary,
    // but after calibration they belong inside the same recording block.
    const auto noteOn = hostTime(callback - 0.006, callback + 0.030);
    const auto noteOff = hostTime(callback - 0.001, callback + 0.030);
    studio.receiveMidi(track.midiInput, juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)).withTimeStamp(noteOn));
    studio.receiveMidi(track.midiInput, juce::MidiMessage::noteOff(1, 60).withTimeStamp(noteOff));
    studio.requestRecordingStop();
    tick(studio, output, 4800);
    int recorded = -1;
    if (studio.finishRecording(recorded).isNotEmpty() || recorded != 0)
        return 1245;
    const auto shortNotes = studio.arrangement().midiClips.front().pattern->notes;
    if (shortNotes.size() != 1 || !near(shortNotes.front().length, 0.01) ||
        !studio.undo() || studio.record({{0, 0, {}, true}}, 0).isNotEmpty())
        return 1246;
    const auto wheel = juce::MidiMessage::pitchWheel(1, 8192);
    for (size_t i = 0; i < MidiPattern::maxEvents; ++i)
        studio.receiveMidi(track.midiInput, wheel);
    if (studio.hasMidiRecordingOverflow())
        return 624;
    studio.receiveMidi(track.midiInput, juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)));
    if (!studio.hasMidiRecordingOverflow())
        return 625;
    tick(studio, output, 1200);
    if (studio.finishRecording(recorded).isNotEmpty() || recorded != 0 || studio.hasMidiRecordingOverflow() ||
        studio.arrangement().midiClips.front().pattern->controls.size() != MidiPattern::maxEvents)
        return 626;
    if (!studio.undo() || studio.record({{0, 0, {}, true}}, 0, {0, 0.1}).isNotEmpty())
        return 627;
    tick(studio, output, 3600);
    studio.receiveMidi(track.midiInput, juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(95)));
    studio.receiveMidi(track.midiInput, juce::MidiMessage::noteOn(2, 64, static_cast<juce::uint8>(78)));
    tick(studio, output, 1200);
    studio.receiveMidi(track.midiInput, juce::MidiMessage::noteOff(2, 64));
    tick(studio, output, 1200);
    studio.receiveMidi(track.midiInput, juce::MidiMessage::noteOff(1, 60));
    tick(studio, output, 1200);
    studio.requestRecordingStop();
    tick(studio, output, 1200);
    if (studio.finishRecording(recorded).isNotEmpty() || recorded != 0)
        return 628;
    const auto clips = studio.arrangement().midiClips;
    if (clips.size() != 2 || clips.front().pattern->notes.size() != 2 || clips.back().pattern->notes.size() != 1)
        return 629;
    const auto& continuation = clips.back().pattern->notes.front();
    return continuation.channel == 1 && continuation.key == 60 && continuation.velocity == 95 &&
           near(continuation.beat, 0) && near(continuation.length, 0.05) ? 0 : 630;
}

int exerciseMixedTempoSection(const juce::File& audio)
{
    Session studio;
    studio.setTempo(120);
    if (studio.importAudio(audio, 0).isNotEmpty() || studio.addTrack({}, true) != 1 ||
        !studio.setTempoChange(2, TempoChange{2, 60, {1, 4}}) ||
        !studio.setTempoChange(3, TempoChange{3, 240, {4, 4}}))
        return 631;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0, 1, 60, 100, 1}, {3, 1, 62, 100, 1}};
    pattern->controls = {{3.5, 0xe0, 0, 64}};
    if (!studio.putMidiClip({juce::Uuid{}, studio.arrangement().tracks[1].id, "Phrase", 0, 4, pattern}) ||
        !studio.setChord({3, 2, 0}))
        return 632;
    studio.setMarker({"Verse", 0, 2});
    if (studio.placeSection(0, 2, false).isNotEmpty() || studio.placeSection(1, 5, false).isNotEmpty())
        return 633;
    const auto copied = studio.arrangement();
    if (copied.markers.size() != 3 || copied.clips.size() != 3 || copied.midiClips.size() != 3)
        return 634;
    const auto timing = copied.timing();
    for (size_t i = 1; i < copied.markers.size(); ++i)
    {
        const auto& section = copied.markers[i];
        const auto& midi = copied.midiClips[i];
        if (!near(section.time, copied.clips[i].start) || !near(*section.end, timing.timeAtQuarter(midi.end())) ||
            midi.pattern->notes.size() != 2 || midi.pattern->controls.size() != 1)
            return 635;
        const auto& note = midi.pattern->notes.back();
        if (!near(timing.timeAtQuarter(midi.beat + note.beat), section.time + 1.5) ||
            !near(timing.timeAtQuarter(midi.beat + note.beat + note.length), section.time + 2.0) ||
            !near(timing.timeAtQuarter(midi.beat + midi.pattern->controls.front().beat), section.time + 1.75) ||
            std::none_of(copied.chords.begin(), copied.chords.end(), [&](const ChordEvent& chord) {
                return chord.root == 2 && near(timing.timeAtQuarter(chord.beat), section.time + 1.5);
            }))
            return 636;
    }
    return 0;
}

int exerciseEffectAutomation(const juce::File& root, const juce::File& audio)
{
    Session studio;
    if (studio.importAudio(audio, 0).isNotEmpty() ||
        !studio.editAutomation(0, AutomationParameter::tone, 0, 0) ||
        !studio.editAutomation(0, AutomationParameter::tone, 0.5, 6) ||
        !studio.editAutomation(0, AutomationParameter::reverb, 0, 0) ||
        !studio.editAutomation(0, AutomationParameter::reverb, 0.9, 0.45f) ||
        !studio.editAutomation(0, AutomationParameter::compression, 0, 0) ||
        !studio.editAutomation(0, AutomationParameter::compression, 0.9, 0.8f))
        return 246;
    const auto file = root.getChildFile("Effect Automation").getChildFile("Envelope.mydaw");
    Session restored;
    if (studio.saveProject(file).isNotEmpty() || restored.openProject(file).isNotEmpty() ||
        restored.arrangement().tracks.front().automation != studio.arrangement().tracks.front().automation)
        return 247;
    const auto adjusted = restored.arrangement();
    Mixer mixer(rate, 1);
    juce::AudioBuffer<float> output(2, static_cast<int>(rate));
    mixer.render(adjusted, output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0);
    if (output.getSample(0, 400) < 0.43f || output.getSample(0, 41000) > 0.19f ||
        Mixer::endFrame(adjusted, rate) <= static_cast<int64_t>(rate))
        return 248;
    auto bypassed = adjusted;
    bypassed.tracks.front().mix.effectsEnabled = false;
    mixer.reset();
    mixer.render(bypassed, output.getArrayOfWritePointers(), 2, output.getNumSamples(), 0);
    return near(output.getSample(0, 41000), 0.5) && Mixer::endFrame(bypassed, rate) == static_cast<int64_t>(rate) ? 0 : 249;
}
}
