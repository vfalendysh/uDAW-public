#include "WorkflowCases.h"
#include "../../Session.h"
#include "../../CompTransitions.h"
#include "../../CrossfadeTools.h"
#include "../../Mixer.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>

namespace workflow_tests
{
int exerciseRetryTake(const juce::File& root)
{
    for (const auto punch : {false, true})
    {
        Session studio;
        studio.setTempo(120);
        if (studio.addTrack("Guitar") != 0 || studio.addTrack("Keys", true) != 1) return 1690;
        auto instrument = studio.arrangement().tracks[1];
        instrument.midiInput = "retry keyboard";
        if (!studio.setTrackSettings(1, instrument)) return 1690;
        const auto input = std::make_shared<TestInput>();
        const std::vector<RecordRoute> routes{{0, 0, input}, {1, 0, {}, true}};
        juce::AudioBuffer<float> output(2, 4800);
        studio.setRange({1, 1.5});
        studio.setPunchEnabled(punch);
        studio.seek(punch ? 0.25 : 1.0);
        const auto playNote = [&](int key) {
            studio.receiveMidi(instrument.midiInput, juce::MidiMessage::noteOn(1, key, static_cast<juce::uint8>(100)));
            tick(studio, output, 1200);
            studio.receiveMidi(instrument.midiInput, juce::MidiMessage::noteOff(1, key));
            tick(studio, output, 1200);
        };
        if (studio.record(routes, 0).isNotEmpty() || studio.canRetryTake()) return 1691;
        playNote(60);
        const auto restart = studio.requestRetryTake();
        std::vector<int> recorded;
        tick(studio, output, 1200);
        if (!restart || !near(*restart, 1.0) || studio.canRetryTake() ||
            studio.finishRecording(recorded).isNotEmpty() || recorded != std::vector{0, 1}) return 1692;
        studio.seek(*restart);
        if (studio.record(routes, 1, {}, true).isNotEmpty() || studio.countInBeats() <= 0 || studio.canRetryTake()) return 1693;
        for (int block = 0; block < 20; ++block) tick(studio, output, 4800);
        input->level = 0.5f;
        playNote(72);
        studio.requestRecordingStop();
        tick(studio, output, 1200);
        recorded.clear();
        if (studio.finishRecording(recorded).isNotEmpty() || recorded != std::vector{0, 1}) return 1694;
        const auto project = studio.arrangement();
        if (project.clips.size() != 2 || project.midiClips.size() != 2 || project.range != TimeRange{1, 1.5}) return 1695;
        for (int pass = 0; pass < 2; ++pass)
        {
            const auto& audio = project.clips[static_cast<size_t>(pass)];
            const auto& midi = project.midiClips[static_cast<size_t>(pass)];
            if (audio.lane != pass + 1 || !near(audio.start, 1.0) || !near(audio.source->samples.getSample(0, 0), (pass + 1) * 0.25) ||
                midi.takeLane != pass + 1 || !near(midi.beat, 2.0) || midi.pattern->notes.size() != 1 ||
                midi.pattern->notes.front().key != 60 + 12 * pass) return 1696;
        }
        if (!punch) continue;
        if (studio.addTrack("Amp mic") != 2) return 1697;
        const auto peer = studio.arrangement().tracks[2].id;
        const auto track = project.tracks.front().id;
        for (const auto& take : project.clips)
        {
            int index = -1;
            if (studio.pasteClip(take, 2, take.start, index).isNotEmpty()) return 1697;
            auto copy = studio.snapshot()[static_cast<size_t>(index)];
            copy.lane = take.lane;
            if (!studio.editClips({{index, copy}})) return 1697;
        }
        if (!studio.setLinkedTracks(track, {track, peer}, studio.revision()) ||
            !studio.compTake(0, {}) || !studio.compMidiTake(project.midiClips[0].id)) return 1697;
        if (studio.saveLinkedComp(track, "Natural").isNotEmpty() ||
            studio.saveLinkedComp(track, "natural").isEmpty() || !studio.compTake(1, {}) ||
            !studio.compMidiTake(project.midiClips[1].id) || studio.saveLinkedComp(track, "Alternate").isNotEmpty()) return 1698;
        const auto file = root.getChildFile("Linked Comp Versions").getChildFile("Project.udaw");
        Session reopened;
        if (studio.saveProject(file, true).isNotEmpty() || reopened.openProject(file).isNotEmpty()) return 1699;
        const auto alternate = reopened.arrangement();
        if (!reopened.setTrackEditLocks({peer}, EditLock::all) ||
            reopened.recallLinkedComp(track, "Natural").isEmpty() || reopened.snapshot() != alternate.clips || !reopened.undo() ||
            reopened.recallLinkedComp(track, "Natural").isNotEmpty()) return 1700;
        const auto natural = reopened.arrangement();
        if (natural.clips.size() != 6 || natural.midiClips != alternate.midiClips ||
            !std::equal(natural.clips.begin(), natural.clips.begin() + 4, alternate.clips.begin()) ||
            std::any_of(natural.clips.begin() + 4, natural.clips.end(), [](const auto& clip) {
                return clip.lane != 0 || !clip.compSource || clip.compSource->lane != 1;
            }) ||
            !reopened.undo() || reopened.snapshot() != alternate.clips || reopened.arrangement().midiClips != alternate.midiClips ||
            !reopened.removeLinkedComp(track, 0) || reopened.recallLinkedComp(track, "Natural").isEmpty() ||
            !reopened.undo() || reopened.recallLinkedComp(track, "Natural").isNotEmpty()) return 1701;
    }
    return 0;
}

int exerciseTrackAlternatives(const juce::File& root, const juce::File& audio)
{
    Session session;
    if (session.importAudio(audio, 0.5).isNotEmpty() || session.addTrack({}, false, true) != 1 ||
        session.addTrack({}, true) != 2) return 567;
    const auto project = session.arrangement();
    const auto source = project.tracks[0].id;
    const auto bus = project.tracks[1].id;
    const auto instrument = project.tracks[2].id;
    if (!session.setTrackOutput(source, bus) || session.createTrackAlternative(source, "Clean slate", true).isNotEmpty() ||
        !session.snapshot().empty() || session.createTrackAlternative(source, "MAIN", false).isEmpty()) return 568;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0.1, 0.25, 60, 100, 1}};
    MidiClip clip {juce::Uuid(), instrument, "Phrase", 0, 4, pattern};
    if (!session.putMidiClip(clip) || session.createTrackAlternative(instrument, "New voicing", false).isNotEmpty()) return 569;
    auto edited = std::make_shared<MidiPattern>(*pattern);
    edited->notes[0].key = 72;
    clip.pattern = edited;
    if (!session.putMidiClip(clip) || !session.moveTrack(0, 1) || !session.updateProjectSettings({}, true)) return 570;
    const auto file = root.getChildFile("Track Alternatives").getChildFile("Project.udaw");
    Session reopened;
    if (session.saveProject(file, true).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
        !reopened.snapshot().empty() || reopened.arrangement().trackAlternatives.at(source).activeName != "Clean slate" ||
        reopened.chooseTrackAlternative(source, 0).isNotEmpty() || reopened.chooseTrackAlternative(instrument, 0).isNotEmpty()) return 571;
    const auto restored = reopened.arrangement();
    if (restored.clips.size() != 1 || restored.clips.front().track != 1 || !near(restored.clips.front().start, 0.5) ||
        restored.tracks[1].outputGroup != bus || restored.midiClips[0].pattern->notes[0].key != 60 ||
        !reopened.undo() || reopened.arrangement().midiClips[0].pattern->notes[0].key != 72 ||
        !reopened.removeTrackAlternative(source, 0) || !reopened.undo()) return 572;
    const auto destination = reopened.addTrack({}, true);
    if (destination < 0) return 1403;
    auto moved = reopened.arrangement().midiClips.front();
    moved.track = reopened.arrangement().tracks[static_cast<size_t>(destination)].id;
    if (!reopened.putMidiClip(moved) || reopened.chooseTrackAlternative(instrument, 0).isNotEmpty() ||
        reopened.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty()) return 1403;
    const auto clips = reopened.arrangement().midiClips;
    if (clips.size() != 2 || clips.front() != moved || clips.back().id == moved.id ||
        clips.back().track != instrument || clips.back().pattern->notes.front().key != 60) return 1403;
    auto legacy = juce::JSON::parse(file);
    if (!legacy.isObject()) return 1404;
    auto* rows = legacy.getDynamicObject()->getProperty("midiClips").getArray();
    if (!rows || rows->size() != 2 || !rows->getReference(1).isObject()) return 1404;
    rows->getReference(1).getDynamicObject()->setProperty("id", moved.id.toString());
    if (!file.replaceWithText(juce::JSON::toString(legacy)) || reopened.openProject(file).isNotEmpty()) return 1404;
    const auto recovered = reopened.arrangement().midiClips;
    if (recovered.size() != 2 || recovered.front() != moved || recovered.back().id == moved.id ||
        recovered.back().track != instrument || recovered.back().pattern->notes.front().key != 60) return 1404;
    rows->swap(0, 1);
    if (!file.replaceWithText(juce::JSON::toString(legacy)) || reopened.openProject(file).isNotEmpty() ||
        reopened.arrangement().midiClips.back() != moved || reopened.saveProject(file).isNotEmpty()) return 1404;
    const auto repaired = reopened.arrangement().midiClips;
    if (reopened.openProject(file).isNotEmpty() || reopened.arrangement().midiClips != repaired) return 1404;
    return 0;
}

int exerciseMidiTakeComp(const juce::File& root)
{
    Session session;
    if (session.addTrack({}, true) != 0) return 558;
    auto channel = session.arrangement().tracks.front();
    channel.midiInput = "test keyboard";
    channel.midiInputName = "Test keyboard";
    session.setRange({0, 0.1});
    session.setLoopEnabled(true);
    if (!session.setTrackSettings(0, channel) || session.record({{0, 0, {}, true}}, 0).isNotEmpty()) return 559;
    juce::AudioBuffer<float> output(2, 4800);
    const auto playNote = [&](int key) {
        session.receiveMidi(channel.midiInput, juce::MidiMessage::noteOn(1, key, static_cast<juce::uint8>(100)));
        tick(session, output, 1200);
        session.receiveMidi(channel.midiInput, juce::MidiMessage::noteOff(1, key));
    };
    session.receiveMidi(channel.midiInput, juce::MidiMessage::controllerEvent(1, 64, 127));
    session.receiveMidi(channel.midiInput, juce::MidiMessage::pitchWheel(1, 10000));
    session.receiveMidi(channel.midiInput, juce::MidiMessage::controllerEvent(1, 1, 42));
    playNote(60);
    tick(session, output, 3600);
    tick(session, output, 4800);
    playNote(72);
    tick(session, output, 1200);
    int recorded = -1;
    if (session.finishRecording(recorded).isNotEmpty() || recorded != 0) return 560;
    const auto recordedProject = session.arrangement();
    if (recordedProject.midiClips.size() != 2 || recordedProject.midiClips[0].takeLane != 1 ||
        recordedProject.midiClips[1].takeLane != 2) return 561;
    const auto& carried = recordedProject.midiClips[1].pattern->controls;
    if (carried != std::vector<MidiControl>{{0, 0xb0, 64, 127}, {0, 0xe0, 16, 78}, {0, 0xb0, 1, 42}})
        return 561;
    Mixer mixer(rate, 1);
    output.clear();
    mixer.render(recordedProject, output.getArrayOfWritePointers(), 2, 4800, 0);
    if (output.getMagnitude(0, 4800) != 0) return 562;
    mixer.setAudition(0, 2);
    mixer.reset();
    mixer.render(recordedProject, output.getArrayOfWritePointers(), 2, 4800, 0);
    if (output.getMagnitude(0, 4800) <= 0) return 563;
    session.seek(0.3);
    if (!session.auditionTakeRange(0, 2, {0, 0.020}, false, recordedProject.revision)) return 1680;
    tick(session, output, 1200);
    if (session.isPlaying() || output.getMagnitude(0, 0, 960) <= 0.001f ||
        output.getMagnitude(0, 960, 240) > 0.0001f || !near(session.position(), 0.020)) return 1681;
    session.endTakeRangeAudition();
    if (!near(session.position(), 0.3) || !session.loopEnabled() || session.arrangement().range != recordedProject.range) return 1682;
    auto favorite = recordedProject.midiClips[1];
    favorite.starred = true;
    if (!session.putMidiClip(favorite)) return 1702;
    const auto first = session.compMidiTake(recordedProject.midiClips[0].id);
    const auto second = session.compMidiTake(recordedProject.midiClips[1].id, {0, 0.017});
    if (!first || !second || session.arrangement().midiClips.size() != 4 || !session.undo() ||
        session.arrangement().midiClips.size() != 3 || !session.redo()) return 564;
    const auto file = root.getChildFile("MIDI Take Comp").getChildFile("Project.udaw");
    Session reopened;
    if (session.saveProject(file, true).isNotEmpty() || reopened.openProject(file).isNotEmpty()) return 565;
    const auto comp = reopened.arrangement().midiClips;
    if (comp.size() != 4 || comp[0].takeLane != 1 || comp[1].takeLane != 2 ||
        comp.back().takeLane != 0 || comp.back().id != *second || comp.back().pattern->notes.empty() ||
        comp.back().pattern->notes.front().key != 72 || !comp[1].starred || comp.back().starred ||
        comp.back().compSource != CompSource{favorite.id, 2, 0})
        return 566;
    const auto before = reopened.arrangement();
    std::vector<juce::Uuid> created;
    if (!reopened.canCopyComp(0, {}) || reopened.canCopyComp(0, {4, 5}) ||
        reopened.duplicateTracks({before.tracks.front()}, false, before.revision, created, TimeRange{}).isNotEmpty() ||
        created.size() != 1)
        return 752;
    const auto copied = reopened.arrangement();
    if (copied.tracks.size() != 2 || copied.tracks[1].id != created.front() || !copied.tracks[1].mix.muted ||
        copied.midiClips.size() != 6 || !std::equal(comp.begin(), comp.end(), copied.midiClips.begin()) ||
        copied.midiClips.back().track != created.front() || copied.midiClips.back().id == comp.back().id ||
        copied.midiClips.back().takeLane != 0 || copied.midiClips.back().pattern != comp.back().pattern ||
        !reopened.undo() || reopened.arrangement().midiClips != comp)
        return 753;
    if (!reopened.canFlattenComp(0) || reopened.flattenComp(before.tracks.front().id, before.revision) ||
        !reopened.flattenComp(before.tracks.front().id, reopened.revision()) ||
        reopened.arrangement().midiClips != std::vector<MidiClip>{comp[2], comp[3]} ||
        reopened.canFlattenComp(0) || !reopened.undo() || reopened.arrangement().midiClips != comp)
        return 756;
    auto section = TempoChange::inherited(1);
    section.overrides.swing = 75;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 2;
    pattern->notes = {{0.5, 0.25, 77, 100, 1}};
    MidiClip swung{juce::Uuid(), favorite.track, "Swung take", 4, 2, pattern};
    swung.takeLane = 1;
    if (!reopened.setTempoChange(1, section) || !reopened.putMidiClip(swung)) return 1703;
    const auto project = reopened.arrangement();
    const auto timing = project.timing();
    const auto phrase = TimeRange{timing.midiTimeAtQuarter(4.5), timing.midiTimeAtQuarter(4.75)};
    const auto selected = reopened.compMidiTake(swung.id, phrase);
    const auto selectedProject = reopened.arrangement();
    const auto& chosen = selectedProject.midiClips.back();
    if (!selected || chosen.id != *selected || !near(chosen.beat, 4.5) || !near(chosen.length, 0.25) ||
        chosen.compSource != CompSource{swung.id, 1, 0.5} || chosen.pattern->notes.empty() ||
        chosen.pattern->notes.front().key != 77) return 1703;
    return 0;
}

int exerciseAudioCompTransitions(const juce::File& root, const juce::File& audio)
{
    Session session;
    if (session.importAudio(audio, 0.5).isNotEmpty() || session.duplicate(0) != 1) return 553;
    auto takes = session.snapshot();
    takes[0].name = "Gentle attack";
    takes[1].name = "Long sustain";
    takes[0].lane = 1;
    takes[1].lane = 2;
    takes[1].start = takes[0].start;
    takes[1].gain = 0.4f;
    takes[1].starred = true;
    if (!session.editClips({{0, takes[0]}, {1, takes[1]}})) return 554;
    session.seek(0.25);
    const auto compareRevision = session.revision();
    const TimeRange comparison{0.6, 0.65};
    juce::AudioBuffer<float> compared(2, 4800);
    if (session.auditionTakeRange(0, 1, comparison, false, compareRevision - 1) ||
        !session.auditionTakeRange(0, 1, comparison, true, compareRevision)) return 1683;
    tick(session, compared, 4800);
    const auto firstPass = compared.getMagnitude(0, 4800);
    if (!session.isPlaying() || firstPass < 0.1f || !near(session.position(), comparison.end) ||
        !session.auditionTakeRange(0, 2, comparison, true, compareRevision)) return 1684;
    tick(session, compared, 4800);
    if (!near(compared.getMagnitude(0, 4800), firstPass * 0.4, 0.02)) return 1685;
    session.endTakeRangeAudition();
    if (session.isPlaying() || !near(session.position(), 0.25) || session.revision() != compareRevision ||
        !session.compTake(0, {0.5, 0.9}) || !session.compTake(1, {0.9, 1.15})) return 1686;
    const auto dry = session.snapshot();
    const auto adjusted = studio::compTransition(dry[2], dry[3], 0.95, 0.04);
    if (!adjusted || !studio::hasCrossfade(adjusted->first, adjusted->second) || !near(adjusted->first.end(), 0.97) ||
        !near(adjusted->second.start, 0.93) || !near(adjusted->second.end(), 1.15) ||
        studio::compTransition(dry[2], dry[3], 0.2, 0.04) ||
        !session.editClips({{2, adjusted->first}, {3, adjusted->second}}) || !session.undo() || session.snapshot() != dry ||
        !session.redo()) return 555;
    const auto file = root.getChildFile("Audio Comp").getChildFile("Project.udaw");
    Session reopened;
    if (session.saveProject(file, true).isNotEmpty() || reopened.openProject(file).isNotEmpty()) return 556;
    const auto restored = reopened.snapshot();
    if (restored.size() != 4 || restored[0].name != takes[0].name || restored[1].name != takes[1].name ||
        !studio::hasCrossfade(restored[2], restored[3]) || !restored[1].starred || restored[3].starred ||
        !restored[2].compSource || restored[2].compSource->id != restored[0].source->id || restored[2].compSource->lane != 1 ||
        !restored[3].compSource || restored[3].compSource->id != restored[1].source->id || restored[3].compSource->lane != 2) return 557;
    const auto before = reopened.arrangement();
    std::vector<juce::Uuid> created;
    const TimeRange selection{0.8, 1.0};
    if (!reopened.canCopyComp(0, selection) || reopened.duplicateTracks({before.tracks.front()}, false, before.revision, created,
            selection).isNotEmpty() || created.size() != 1)
        return 754;
    const auto copied = reopened.arrangement();
    if (copied.tracks.size() != 2 || copied.tracks[1].id != created.front() || !copied.tracks[1].mix.muted ||
        copied.clips.size() != 6 || !std::equal(restored.begin(), restored.end(), copied.clips.begin()) ||
        copied.clips[4].track != 1 || copied.clips[5].track != 1 || copied.clips[4].lane != 0 || copied.clips[5].lane != 0 ||
        !near(copied.clips[4].start, selection.start) || !near(copied.clips[5].end(), selection.end) ||
        !studio::hasCrossfade(copied.clips[4], copied.clips[5]) ||
        !reopened.undo() || reopened.snapshot() != restored || !reopened.redo() || reopened.snapshot() != copied.clips)
        return 755;
    if (!reopened.undo()) return 757;
    const auto coveredTake = restored[0].section(0.5, 1.15, before.timing());
    if (!reopened.editClips({{0, coveredTake}}) || !reopened.setClipEditLocks({0}, {}, EditLock::position) ||
        reopened.canFlattenComp(0) || reopened.flattenComp(before.tracks.front().id, reopened.revision()) ||
        !reopened.undo() || !reopened.canFlattenComp(0))
        return 758;
    if (!reopened.flattenComp(before.tracks.front().id, reopened.revision()) ||
        reopened.snapshot() != std::vector<Clip>{restored[1], restored[2], restored[3]} ||
        !reopened.undo() || reopened.snapshot() != std::vector<Clip>{coveredTake, restored[1], restored[2], restored[3]})
        return 759;
    return 0;
}

int exerciseEditLocks(const juce::File& root, const juce::File& audio)
{
    Session session;
    if (session.importAudio(audio, 0).isNotEmpty() || session.addTrack({}, true) != 1 || session.duplicate(0) != 1)
        return 546;
    const auto track = session.arrangement().tracks[1].id;
    MidiClip midi {juce::Uuid(), track, "Phrase", 8, 4, std::make_shared<MidiPattern>()};
    if (!session.putMidiClip(midi) || !session.setClipEditLocks({1}, {midi.id}, EditLock::position))
        return 547;
    const auto before = session.arrangement();
    auto changed = before.clips[1];
    changed.start += 0.25;
    if (session.editClips({{1, changed}}) || session.removeClips({0}, RippleMode::allTracks) ||
        session.insertGap({0.1, 0.2}).isEmpty() || session.removeMidiClip(midi.id) || session.removeTrack(0) ||
        session.revision() != before.revision || session.snapshot() != before.clips)
        return 548;
    changed = before.clips[1];
    changed.gain = 0.5f;
    midi.muted = true;
    if (!session.editClips({{1, changed}}) || !session.putMidiClip(midi) ||
        !session.setClipEditLocks({1}, {midi.id}, EditLock::all) || !session.setTrackEditLocks({track}, EditLock::position))
        return 549;
    changed.gain = 1;
    midi.muted = false;
    if (session.editClips({{1, changed}}) || session.putMidiClip(midi) || session.moveTrack(0, 1))
        return 550;
    const auto file = root.getChildFile("Edit Locks").getChildFile("Project.udaw");
    Session reopened;
    if (session.saveProject(file, true).isNotEmpty() || reopened.openProject(file).isNotEmpty()) return 551;
    const auto restored = reopened.arrangement();
    if (restored.clips[1].editLock != EditLock::all || restored.midiClips[0].editLock != EditLock::all ||
        restored.tracks[1].editLock != EditLock::position || !reopened.undo() ||
        reopened.arrangement().tracks[1].editLock != EditLock::none)
        return 552;
    return 0;
}

int exerciseInsertGap(const juce::File& root, const juce::File& audio)
{
    Session studio;
    if (studio.importAudio(audio, 0.5).isNotEmpty() || studio.addTrack({}, true) != 1 ||
        !studio.setTempoChange(2, TempoChange{2, 60, {4, 4}}))
        return 410;
    const auto track = studio.arrangement().tracks[1].id;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0.5, 1.0, 60, 100, 1}, {2, 0.5, 62, 100, 1}};
    const MidiClip phrase {juce::Uuid{}, track, "Phrase", 1, 3, pattern};
    const MidiClip later {juce::Uuid{}, track, "Later", 5, 3, pattern};
    if (!studio.putMidiClip(phrase) || !studio.putMidiClip(later) ||
        !studio.setChord({0, 0, 0}) || !studio.setChord({4, 2, 1}) ||
        !studio.editAutomation(0, AutomationParameter::gain, 0.5, 0.5f) ||
        !studio.editAutomation(0, AutomationParameter::gain, 1.5, 1.5f))
        return 411;
    studio.setMarker({"Verse", 0.5, 1.5});
    studio.setMarker({"Hook", 3, std::nullopt});
    constexpr TimeRange gap {1, 2};
    studio.setRange(gap);
    const auto before = studio.arrangement();
    if (studio.insertGap(gap).isNotEmpty())
        return 412;
    const auto after = studio.arrangement();
    const auto timing = after.timing();
    if (after.range != gap || after.tempoChanges != before.tempoChanges || after.clips.size() != 2 ||
        after.clips[0].start != 0.5 || after.clips[0].out != 0.5 ||
        after.clips[1].start != gap.end || after.clips[1].in != 0.5 || after.clips[1].source != before.clips[0].source)
        return 413;
    const std::vector<ChordEvent> expectedChords {{0, 0, 0}, {2, 0, ChordEvent::noChord}, {4, 0, 0}, {5, 2, 1}};
    const Envelope expectedGain {{0.5, 0.5f}, {1, 1.0f}, {2, 1.0f}, {2.5, 1.5f}};
    if (after.markers != std::vector<TimelineMarker>{{"Verse", 0.5, 2.5}, {"Hook", 4, std::nullopt}} ||
        after.chords != expectedChords || after.tracks[0].automation[0] != expectedGain)
        return 414;
    if (after.midiClips.size() != 3 || after.midiClips[0].id != phrase.id || after.midiClips[0].end() != 2 ||
        after.midiClips[1].id == phrase.id || after.midiClips[1].beat != 4 || after.midiClips[1].length != 1 ||
        after.midiClips[1].pattern->notes != std::vector<MidiNote>{{0, 0.25, 60, 100, 1}, {0.5, 0.25, 62, 100, 1}} ||
        after.midiClips[2].id != later.id || !near(timing.timeAtQuarter(after.midiClips[2].beat), 4))
        return 415;
    Mixer renderer(rate, after.tracks.size());
    juce::AudioBuffer<float> output(2, 4800);
    renderer.render(after, output.getArrayOfWritePointers(), 2, output.getNumSamples(), 72000);
    if (output.getMagnitude(0, 0, output.getNumSamples()) != 0 || !studio.undo() ||
        studio.arrangement().clips != before.clips || studio.arrangement().chords != before.chords || !studio.redo() ||
        studio.arrangement().clips != after.clips || studio.arrangement().tracks[0].automation[0] != expectedGain)
        return 416;
    const auto file = root.getChildFile("Gap").getChildFile("Project.udaw");
    Session reopened;
    if (studio.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
        reopened.arrangement().chords != expectedChords || reopened.arrangement().midiClips.size() != 3)
        return 417;
    if (studio.importAudio(audio, Session::maxTime - 1).isNotEmpty())
        return 418;
    const auto revision = studio.revision();
    if (studio.insertGap(gap).isEmpty() || studio.revision() != revision)
        return 419;
    return 0;
}

int exerciseTimelineTime(const juce::File& audio)
{
    Session studio;
    if (studio.importAudio(audio, 0.5).isNotEmpty() || studio.addTrack({}, true) != 1 ||
        !studio.setTempoChange(2, TempoChange{2, 60, {4, 4}}))
        return 510;
    const auto id = studio.arrangement().tracks[1].id;
    auto notes = std::make_shared<MidiPattern>();
    notes->notes = {{1, 0.5, 60, 100, 1}, {2.5, 0.5, 62, 100, 1}};
    if (!studio.putMidiClip({juce::Uuid{}, id, "Phrase", 1, 4, notes}) ||
        !studio.editAutomation(0, AutomationParameter::gain, 1.25, 0.8f) ||
        !studio.editAutomation(0, AutomationParameter::gain, 2, 1.2f) ||
        !studio.setChord({2.5, 0, 0}) || !studio.setChord({4, 2, 0}))
        return 511;
    studio.setMarker({"Inside", 1.25, {}});
    studio.setMarker({"After", 2, {}});
    juce::PluginDescription description;
    description.name = "Timing fixture";
    description.pluginFormatName = "VST3";
    description.fileOrIdentifier = "Unavailable timing fixture.vst3";
    PluginSlot insert {description.name, description.createXml()->toString(), {}, {}, false};
    insert.automation.push_back({"threshold", {{1.25, 0.25f}, {2.0, 0.75f}}});
    auto settings = studio.arrangement().tracks.front();
    settings.plugins.push_back(insert);
    auto master = studio.arrangement().master;
    master.plugins.push_back(insert);
    if (!studio.setTrackSettings(0, settings) || !studio.setMasterSettings(master)) return 1226;
    const auto before = studio.arrangement();
    const TimeRange range {1, 1.5};
    std::optional<Session::TimeClipboard> clipboard;
    using Edit = Session::TimeEdit;
    if (studio.editTime(range, Edit::copy, clipboard).isNotEmpty() || !clipboard || studio.revision() != before.revision ||
        studio.editTime(range, Edit::cut, clipboard).isNotEmpty())
        return 512;
    const auto cut = studio.arrangement();
    if (cut.clips.size() != 1 || cut.clips.front().end() != 1 || cut.midiClips.size() != 2 ||
        cut.markers != std::vector<TimelineMarker>{{"After", 1.5, {}}} || cut.tempoChanges != before.tempoChanges ||
        cut.tracks[0].automation[0].back().time != 1.5 ||
        cut.tracks[0].plugins[0].automation[0].points.back() != AutomationPoint{1.5, 0.75f} ||
        cut.master.plugins[0].automation[0].points.back() != AutomationPoint{1.5, 0.75f})
        return 513;
    if (studio.pasteTime(*clipboard, 4).isNotEmpty())
        return 514;
    const auto pasted = studio.arrangement();
    if (pasted.clips.size() != 2 || pasted.clips.back().start != 4 || pasted.clips.back().end() != 4.5 ||
        !near(pasted.timing().timeAtQuarter(pasted.midiClips.back().beat), 4) ||
        !near(pasted.timing().timeAtQuarter(pasted.midiClips.back().end()), 4.5) ||
        pasted.markers.back().time != 4.25 || pasted.tracks[0].automation[0].back().time != 4.5 ||
        pasted.tracks[0].plugins[0].automation[0].points.back() != AutomationPoint{4.5, 0.75f} ||
        pasted.master.plugins[0].automation[0].points.back() != AutomationPoint{4.5, 0.75f} ||
        !studio.undo() || !studio.undo() || studio.arrangement().midiClips != before.midiClips)
        return 515;
    if (studio.editTime(range, Edit::duplicate, clipboard).isNotEmpty() ||
        studio.arrangement().clips.back().start != 1.5 || studio.arrangement().markers.back().time != 1.75 ||
        studio.editTime({1.5, 2}, Edit::remove, clipboard).isNotEmpty() ||
        studio.arrangement().clips != before.clips)
        return 516;
    const auto revision = studio.revision();
    if (studio.pasteTime(*clipboard, Session::maxTime - 0.25).isEmpty() || studio.revision() != revision)
        return 517;

    Session smooth;
    if (smooth.addTrack() < 0) return 1231;
    auto smoothTrack = smooth.arrangement().tracks.front();
    const PluginAutomation ramp {"threshold", {{0, 0}, {8, 1}}, AutomationShape::smooth};
    insert.automation = {ramp};
    smoothTrack.plugins = {insert};
    if (!smooth.setTrackSettings(0, smoothTrack)) return 1231;
    const auto checkRamp = [&](TimeRange range, double offset) {
        const auto lane = smooth.arrangement().tracks.front().plugins.front().automation.front();
        if (!lane.valid() || lane.shape != AutomationShape::smooth) return false;
        for (int sample = 1; sample < 200; ++sample)
        {
            const auto time = range.start + range.length() * sample / 200;
            if (std::abs(lane.valueAt(time + offset) - ramp.valueAt(time)) > 0.004)
                return false;
        }
        return true;
    };
    if (smooth.insertGap({2, 3}).isNotEmpty() || !checkRamp({0, 2}, 0) || !checkRamp({2, 8}, 1) || !smooth.undo())
        return 1232;
    if (smooth.editTime({2, 5}, Edit::cut, clipboard).isNotEmpty() || !clipboard ||
        !checkRamp({0, 2}, 0) || !checkRamp({5, 8}, -3) || !smooth.undo())
        return 1233;
    if (smooth.pasteTime(*clipboard, 6).isNotEmpty() ||
        !checkRamp({0, 6}, 0) || !checkRamp({2, 5}, 4) || !checkRamp({6, 8}, 3))
        return 1234;
    if (!smooth.undo()) return 1278;
    for (const auto shape : {AutomationShape::linear, AutomationShape::stepped})
    {
        const PluginAutomation original{"threshold", {{0, 0}, {2, 0.5f}, {4, 1}}, shape};
        smoothTrack.plugins.front().automation = {original};
        if (!smooth.setTrackSettings(0, smoothTrack)) return 1278;
        const auto lane = [&] { return smooth.arrangement().tracks.front().plugins.front().automation.front(); };
        if (smooth.editTime({1, 3}, Edit::copy, clipboard).isNotEmpty() || !clipboard ||
            smooth.pasteTime(*clipboard, 10).isNotEmpty()) return 1279;
        const auto pastedLane = lane();
        if (!near(pastedLane.valueAt(8), 1) || !near(pastedLane.valueAt(10.5), original.valueAt(1.5)) ||
            !near(pastedLane.valueAt(11.5), original.valueAt(2.5)) || !near(pastedLane.valueAt(12), 1) ||
            !smooth.undo() || smooth.editTime({1, 3}, Edit::remove, clipboard).isNotEmpty() ||
            !near(lane().valueAt(0.5), original.valueAt(0.5)) || !near(lane().valueAt(1.25), original.valueAt(3.25)) ||
            !smooth.undo()) return 1280;
        smooth.setMarker({"Verse", 0, 4});
        for (bool move : {false, true})
        {
            if (smooth.placeSection(0, 8, move).isNotEmpty()) return 1281;
            const auto placed = lane();
            if (!near(placed.valueAt(9), original.valueAt(1)) || !near(placed.valueAt(11), original.valueAt(3)) ||
                !near(placed.valueAt(3), move ? 0 : original.valueAt(3)) || !smooth.undo()) return 1281;
        }
    }
    return 0;
}
}
