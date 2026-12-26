#include "WorkflowCases.h"
#include "../../Session.h"
#include "../../AudioFileFormats.h"
#include "../../Mixer.h"
#include "../../SilenceScan.h"
#include "../../SelectionEffects.h"
#include "../../ExportLoudness.h"
#include "../../RenderQueuePreset.h"
#include <cmath>
#include <iostream>

namespace workflow_tests
{
int runEditingWorkflowTests(const juce::File& root)
{
    {
        auto fixture = std::make_unique<Session>();
        auto& studio = *fixture;
        studio.addTrack();
        auto source = std::make_shared<AudioSource>();
        source->name = "Silence test";
        source->rate = rate;
        source->samples.setSize(2, static_cast<int>(rate));
        source->samples.clear();
        juce::FloatVectorOperations::fill(source->samples.getWritePointer(0, 4800), 0.5f, 4800);
        juce::FloatVectorOperations::fill(source->samples.getWritePointer(1, 24000), 0.5f, 4800);
        int index = -1, first = -1;
        if (studio.pasteClip({source, 0, 0, 1}, 0, 2, index).isNotEmpty()) return 401;
        const auto original = studio.snapshot()[0];
        const auto scan = SilenceScan::measure(original);
        const auto spans = scan.keep(-40, 0.08, 0.02);
        if (spans.size() != 2 || !near(spans[0].start, 0.08) || !near(spans[0].end, 0.22) ||
            !near(spans[1].start, 0.48) || !near(spans[1].end, 0.62) ||
            studio.removeSilence(index, spans, studio.revision() + 1, first) ||
            !studio.removeSilence(index, spans, studio.revision(), first) || first != 0) return 402;
        const auto parts = studio.snapshot();
        if (parts.size() != 2 || parts[0].source != original.source || parts[1].source != original.source ||
            !near(parts[0].start, 2.08) || !near(parts[1].start, 2.48) ||
            !studio.undo() || studio.snapshot() != std::vector{original}) return 403;
    }
    {
        auto fixture = std::make_unique<Session>();
        auto& studio = *fixture;
        studio.addTrack({}, true);
        studio.addTrack({}, true);
        const auto project = studio.arrangement();
        const auto track = project.tracks[0].id;
        auto section = TempoChange::inherited(1);
        section.overrides.swing = 75;
        if (!studio.setTempoChange(1, section)) return 404;
        studio.seek(1.875);
        studio.setMidiMonitorTracks({track}, track);
        studio.receiveMidi({}, juce::MidiMessage::controllerEvent(2, 64, 127));
        studio.receiveMidi({}, juce::MidiMessage::noteOn(2, 65, static_cast<juce::uint8>(93)));
        studio.receiveMidi({}, juce::MidiMessage::pitchWheel(2, 9216));
        studio.receiveMidi({}, juce::MidiMessage::noteOff(2, 65));
        if (!studio.canCaptureRecentMidi()) return 404;
        const auto captured = studio.captureRecentMidi();
        const auto clips = studio.arrangement().midiClips;
        if (!captured || clips.size() != 1 || clips[0].id != *captured || clips[0].track != track || clips[0].beat != 3.5 ||
            clips[0].pattern->notes.size() != 1 || clips[0].pattern->notes[0].velocity != 93 ||
            clips[0].pattern->notes[0].channel != 2 || clips[0].pattern->controls.size() != 2 ||
            studio.canCaptureRecentMidi() || !studio.undo() || !studio.arrangement().midiClips.empty()) return 405;
        studio.playInstrumentPad(track, juce::MidiMessage::noteOn(1, 38, static_cast<juce::uint8>(100)));
        if (!studio.canCaptureRecentMidi()) return 406;
        studio.setMidiMonitorTracks({}, project.tracks[1].id);
        if (studio.canCaptureRecentMidi() || studio.captureRecentMidi()) return 407;
    }
    {
        auto fixture = std::make_unique<Session>();
        auto& studio = *fixture;
        studio.addTrack();
        auto source = std::make_shared<AudioSource>();
        source->name = "Selection FX test";
        source->rate = rate;
        source->samples.setSize(1, static_cast<int>(rate));
        juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), 0.5f, static_cast<int>(rate));
        int index = -1, take = -1;
        if (studio.pasteClip({source, 0, 0, 1, 0.5f}, 0, 2, index).isNotEmpty()) return 408;
        const auto project = studio.arrangement();
        const auto original = project.clips[0];
        const auto clip = original.section(2.25, 2.75);
        const std::atomic<bool> cancelled {false};
        std::shared_ptr<AudioSource> rendered;
        if (SelectionEffects::render(clip, {}, project.timing(), rate, 16 << 20, cancelled, rendered).isNotEmpty() ||
            !rendered || rendered->samples.getNumSamples() != 24000 || !near(rendered->samples.getSample(1, 100), 0.25f))
            return 409;
        if (studio.addProcessedTake(index, {2.25, 2.75}, rendered, project.revision + 1, take) ||
            !studio.addProcessedTake(index, {2.25, 2.75}, rendered, project.revision, take) || take != 1) return 410;
        const auto clips = studio.snapshot();
        if (clips.size() != 2 || clips[0] != original || clips[1].lane != 1 ||
            clips[1].start != 2.25 || clips[1].duration() != 0.5 || clips[1].gain != 1 || !studio.undo() ||
            studio.snapshot() != std::vector{original}) return 411;
    }
    {
        auto fixture = std::make_unique<Session>();
        auto& studio = *fixture;
        studio.addTrack();
        studio.addTrack();
        auto source = std::make_shared<AudioSource>();
        source->name = "Linked editing test";
        source->rate = rate;
        source->samples.setSize(1, static_cast<int>(rate));
        for (int frame = 0; frame < static_cast<int>(rate); ++frame)
            source->samples.setSample(0, frame, static_cast<float>(0.2 * std::sin(2800 * frame / rate)));
        int index = -1;
        for (int track = 0; track < 2; ++track)
            if (studio.pasteClip({source, 0, 0, 1}, track, 2, index).isNotEmpty()) return 415;
        const auto tracks = studio.arrangement().tracks;
        if (!studio.setLinkedTracks(tracks[0].id, {tracks[0].id, tracks[1].id}, studio.revision())) return 416;
        const auto original = studio.snapshot();
        if (studio.split(0, 2.5) != 1) return 417;
        const auto split = studio.snapshot();
        if (split.size() != 4 || split[1].start != 2.5 || split[3].start != 2.5 ||
            !studio.undo() || studio.snapshot() != original) return 418;
        const auto trimmed = original[0].section(2.25, 3);
        if (studio.rippleTrim(0, trimmed, RippleMode::off, studio.revision() + 1) ||
            !studio.rippleTrim(0, trimmed, RippleMode::off, studio.revision()) ||
            studio.snapshot()[1].start != 2.25 || studio.snapshot()[1].in != 0.25 ||
            !studio.undo() || studio.snapshot() != original) return 419;
        int take = -1;
        if (!studio.addProcessedTake(0, {2, 3}, source, studio.revision(), take) || take != 2 ||
            !studio.addProcessedTake(1, {2, 3}, source, studio.revision(), index) || index != 3 ||
            !studio.compTake(take, {2.4, 2.6})) return 420;
        const auto comped = studio.snapshot();
        if (std::count_if(comped.begin(), comped.end(), [](const auto& clip) {
                return clip.lane == 0 && near(clip.start, 2.4) && near(clip.end(), 2.6);
            }) != 2 || !studio.undo() || !studio.undo() || !studio.undo() || studio.snapshot() != original) return 421;
        std::vector<std::pair<int, Clip>> edits {{0, original[0]}, {1, original[1]}};
        if (Session::renderLinkedWarp(edits, {{0.45, 0.5}}, studio.audioMemoryAvailable()).isNotEmpty() ||
            edits[0].second.source == original[0].source || edits[1].second.source == original[1].source) return 422;
        double signal = 0, difference = 0;
        for (int frame = 0; frame < static_cast<int>(rate); ++frame)
        {
            const auto left = edits[0].second.source->samples.getSample(0, frame);
            const auto right = edits[1].second.source->samples.getSample(0, frame);
            signal += left * left;
            difference += (left - right) * (left - right);
        }
        if (!(signal > 0 && difference / signal < 0.0001))
        {
            std::cerr << "Linked warp signal energy " << signal << ", difference " << difference << '\n';
            return 423;
        }
        if (!studio.installRenderedClips(edits, studio.revision())) return 424;
        const auto projectFile = root.getChildFile("Linked editing").getChildFile("Linked.udaw");
        auto reopenedFixture = std::make_unique<Session>();
        auto& reopened = *reopenedFixture;
        if (studio.saveProject(projectFile).isNotEmpty() || reopened.openProject(projectFile).isNotEmpty()) return 425;
        const auto reopenedTracks = reopened.arrangement().tracks;
        if (reopenedTracks[0].editGroup.isNull() || reopenedTracks[0].editGroup != reopenedTracks[1].editGroup ||
            !reopened.undo() || reopened.arrangement().tracks[1].editGroup != reopenedTracks[1].editGroup) return 426;
    }
    if (const auto result = exercisePluginParameterHistory(root); result != 0) return result;
    if (const auto result = exerciseGuitarPatches(root); result != 0) return result;
    if (const auto result = exerciseStudioTrackPatches(root); result != 0) return result;
    if (const auto result = exerciseBassSteps(root); result != 0) return result;
    if (const auto result = exerciseSpeakerRoom(root); result != 0) return result;
    if (const auto result = exerciseOpticalRack(root); result != 0) return result;
    if (const auto result = exerciseLinkedBus(root); result != 0) return result;
    if (const auto result = exerciseRecordingTools(); result != 0) return result;
    if (const auto result = exerciseAutoScore(root); result != 0) return result;
    if (const auto result = exerciseSamplerRoot(root); result != 0)
        return result;
    if (const auto result = exerciseSamplerPads(root); result != 0)
        return result;
    if (const auto result = exerciseVocalChopPatch(root); result != 0) return result;
    if (const auto result = exerciseMultisamplePatch(root); result != 0) return result;
    if (const auto result = exerciseMidiPrograms(root); result != 0) return result;
    if (const auto result = exerciseSamplerZones(root); result != 0)
        return result;
    if (const auto result = exerciseSoundDesign(root); result != 0)
        return result;
    if (const auto result = exerciseRecordingEdits(root); result != 0)
        return result;
    if (const auto result = exerciseJoinAudioClips(); result != 0)
        return result;
    if (const auto result = exerciseDeviceAutomation(root); result != 0)
        return result;
    if (const auto result = exerciseMixGainTrim(root); result != 0)
        return result;
    if (const auto result = exerciseExportHeadroom(root); result != 0) return result;
    if (const auto result = exerciseMidi(root); result != 0)
        return result;
    if (const auto result = exerciseMidiEdgeCases(root); result != 0)
        return result;
    if (const auto result = exerciseMidiSwingExport(root); result != 0) return result;
    if (const auto result = exerciseMidiTrackTrailingRests(root); result != 0)
        return result;
    if (const auto result = exerciseAdjoiningMidiPedals(root); result != 0)
        return result;
    if (const auto result = exerciseMusicEdits(root); result != 0)
        return result;
    if (const auto result = exerciseAdjacentMidiNotesWireOrder(root); result != 0)
        return result;
    if (const auto result = exerciseOverlappingMidiNotesWireOrder(root); result != 0)
        return result;
    if (const auto result = exerciseMidiRecordingEdges(); result != 0) return result;
    if (const auto result = exerciseMidiProcessorChain(root); result != 0) return result;
    if (const auto result = exerciseMidiScaleLock(root); result != 0) return result;
    if (const auto result = exerciseComputerKeyboard(root); result != 0) return result;
    if (const auto result = exerciseRecordingPreviews(); result != 0)
        return result;
    if (const auto result = exerciseRecordingVersions(root); result != 0) return result;
    if (const auto result = exerciseMidiPunch()) return result;
    {
        const auto timingSession = std::make_unique<Session>();
        auto& timing = *timingSession;
        if (timing.addTrack({}, true) != 0 || !timing.setTempoChange(2, TempoChange{2, 60, {3, 4}}) ||
            !timing.setTempoChange(3, TempoChange{3, 240, {6, 8}}))
            return 353;
        const std::array oddBars {TempoChange{2, 120, {5, 8}}, TempoChange{3, 120, {4, 4}}};
        const TempoMap oddMap {120, {4, 4}, oddBars};
        if (!near(oddMap.snap(3.25, 4), 3.25) || !near(oddMap.snap(3.17, 4), 3.25) ||
            !near(oddMap.snap(3.74, 4), 3.75))
            return 363;
        const auto initial = timing.arrangement();
        const auto map = initial.timing();
        if (!near(map.timeAtBar(3), 5.0) || !near(map.timeAtBar(4), 5.75) || !near(map.quarterAtTime(3.0), 5.0) ||
            !near(map.timeAtQuarter(5.0), 3.0) || !near(map.snap(5.72, 0), 5.75))
            return 354;
        auto pattern = std::make_shared<MidiPattern>();
        pattern->beats = 6;
        pattern->notes = {{1.0, 0.6, 60, 100, 1}, {3.5, 1.0, 67, 100, 1}};
        if (!timing.putMidiClip({juce::Uuid{}, initial.tracks[0].id, "Tempo test", 4, 6, pattern}))
            return 355;
        const auto project = timing.arrangement();
        Mixer renderer(rate, 1);
        juce::AudioBuffer<float> rendered(2, 9600);
        renderer.render(project, rendered.getArrayOfWritePointers(), 2, 9600, 139200);
        if (rendered.getMagnitude(0, 0, 4800) != 0 || rendered.getMagnitude(0, 4800, 4800) < 0.01f)
            return 356;
        timing.setClick(true);
        timing.seek(1.9);
        timing.togglePlayback();
        tick(timing, rendered, 9600);
        if (rendered.getMagnitude(0, 0, 4800) != 0 || rendered.getMagnitude(0, 4800, 4800) < 0.05f)
            return 361;
        timing.seek(2.4);
        tick(timing, rendered, 9600);
        if (rendered.getMagnitude(0, 0, 9600) != 0)
            return 362;
        timing.stop();
        const auto file = root.getChildFile("Tempo map").getChildFile("Project.mydaw");
        Session reopened;
        if (timing.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
            reopened.arrangement().tempoChanges != project.tempoChanges || !reopened.setTempoChange(3, std::nullopt) ||
            !reopened.undo() || reopened.arrangement().tempoChanges != project.tempoChanges)
            return 357;
        const auto midiFile = root.getChildFile("Tempo map.mid");
        if (timing.exportMidi(midiFile, {}, project.tracks.front().id, {2.5, 5.4}).isNotEmpty())
            return 358;
        juce::MidiFile midi;
        auto stream = midiFile.createInputStream();
        if (!stream || !midi.readFrom(*stream))
            return 359;
        juce::MidiMessageSequence tempi;
        midi.findAllTempoEvents(tempi);
        if (tempi.getNumEvents() != 2 || !near(tempi.getEventTime(1), 2400) ||
            !near(tempi.getEventPointer(0)->message.getTempoSecondsPerQuarterNote(), 1.0) ||
            !near(tempi.getEventPointer(1)->message.getTempoSecondsPerQuarterNote(), 0.25))
            return 360;
    }
    const auto audio = root.getChildFile("Electric #1.WAV");
    const auto lossless = root.getChildFile("Lossless & drums.flac");
    juce::WavAudioFormat wavFixture;
    juce::FlacAudioFormat flac;
    if (!createFixture(audio, wavFixture) || !createFixture(lossless, flac))
        return 122;
    {
        auto preview = std::make_shared<AudioSource>();
        const auto auditionSession = std::make_unique<Session>();
        auto& audition = *auditionSession;
        if (AudioFileFormats::readPreview(lossless, 44100, *preview).isNotEmpty() ||
            preview->rate != 44100 || preview->samples.getNumChannels() != 2 || !audition.setAudioRates({44100, 48000, 0}) ||
            !audition.previewAudio(preview) || !audition.isPreviewingAudio() ||
            !audition.arrangement().clips.empty() ||
            preview->samples.getMagnitude(0, 0, preview->samples.getNumSamples()) <= 0.05f)
            return 337;
    }
    {
        const auto rippleSession = std::make_unique<Session>();
        auto& ripple = *rippleSession;
        if (ripple.importAudio(audio, 0).isNotEmpty() || ripple.importAudio(audio, 0.5).isNotEmpty() ||
            ripple.importAudio(audio, 2.25).isNotEmpty() || ripple.importAudio(audio, 4).isNotEmpty() ||
            ripple.addTrack({}, true) != 4 || !ripple.setTempoChange(2, TempoChange{2, 60, {4, 4}}))
            return 377;
        const auto original = ripple.arrangement();
        const auto id = original.tracks[4].id;
        auto pattern = std::make_shared<MidiPattern>();
        pattern->notes.push_back({0, 1, 60, 100, 1});
        if (!ripple.putMidiClip({juce::Uuid{}, id, "Middle", 4, 4, pattern}) ||
            !ripple.putMidiClip({juce::Uuid{}, id, "Later", 6, 4, pattern}) ||
            !ripple.removeClips({0, 1, 2}, RippleMode::allTracks))
            return 377;
        const auto deleted = ripple.arrangement();
        const auto timing = deleted.timing();
        if (!near(deleted.clips.front().start, 1.5) ||
            !near(timing.timeAtQuarter(deleted.midiClips[0].beat), 0.5) ||
            !near(timing.timeAtQuarter(deleted.midiClips[1].beat), 1.5) ||
            deleted.midiClips[1].pattern != pattern || !ripple.undo())
            return 378;
        if (!ripple.rippleTrim(0, original.clips[0].section(0, 0.25), RippleMode::allTracks))
            return 379;
        const auto trimmed = ripple.arrangement();
        if (!near(trimmed.clips[3].start, 3.25) ||
            !near(timing.timeAtQuarter(trimmed.midiClips[0].beat), 1.25) ||
            !near(timing.timeAtQuarter(trimmed.midiClips[1].beat), 3.25) || !ripple.undo())
            return 379;
        if (!ripple.removeClips({0}, RippleMode::track) || ripple.arrangement().midiClips[1].beat != 6)
            return 379;
    }
    if (const auto result = exerciseDrummer(root, audio); result != 0)
        return result;
    if (const auto result = exerciseAutoBass(); result != 0)
        return result;
    if (const auto result = exerciseRhythmStyles(root); result != 0)
        return result;
    if (const auto result = exerciseSections(audio); result != 0)
        return result;
    if (const auto result = exerciseInsertGap(root, audio); result != 0)
        return result;
    if (const auto result = exerciseTrackRange(root, audio); result != 0)
        return result;
    if (const auto result = exerciseAudioHarmony(root); result != 0)
        return result;
    if (const auto result = exerciseTimelineTime(audio); result != 0)
        return result;
    if (const auto result = exerciseClipSync(root, audio); result != 0)
        return result;
    if (const auto result = exerciseAudioTrim(audio); result != 0)
        return result;
    if (const auto result = exerciseCrossfadeEditing(audio); result != 0)
        return result;
    if (const auto result = exerciseLauncherPerformance(root); result != 0)
        return result;
    if (const auto result = exerciseLauncherPlayback(root); result != 0)
        return result;
    if (const auto result = exerciseClipLauncher(root); result != 0)
        return result;
    if (const auto result = exerciseClipTransactions(root); result != 0)
        return result;
    if (const auto result = exerciseSampleBatchEditing(root); result != 0)
        return result;
    if (const auto result = exerciseZeroCrossingState(root); result != 0)
        return result;
    if (const auto result = exerciseZeroCrossingSearch(); result != 0)
        return result;
    if (const auto result = exerciseDropTrackClips(); result != 0)
        return result;
    if (const auto result = exerciseReverseReverbOptions(); result != 0)
        return result;
    if (const auto result = exerciseReverseReverbExport(root); result != 0)
        return result;
    if (const auto result = exerciseStemSeparation(root); result != 0)
        return result;
    if (const auto result = exerciseSixStemSeparation(root); result != 0)
        return result;
    if (const auto result = exerciseDetailedNotePitch(root); result != 0)
        return result;
    if (const auto result = exerciseClipPitchEnvelope(root); result != 0)
        return result;
    if (const auto result = exerciseSampleBatchPlayback(root); result != 0)
        return result;
    if (const auto result = exerciseBatchTracks(root, audio); result != 0)
        return result;
    if (const auto result = exerciseClipGroups(root, audio); result != 0)
        return result;
    if (const auto result = exerciseEditLocks(root, audio); result != 0)
        return result;
    if (const auto result = exerciseAudioCompTransitions(root, audio); result != 0)
        return result;
    if (const auto result = exerciseMidiTakeComp(root); result != 0)
        return result;
    if (const auto result = exerciseRetryTake(root); result != 0)
        return result;
    if (const auto result = exerciseTrackAlternatives(root, audio); result != 0)
        return result;
    if (const auto result = exerciseAudioLoop(root, audio); result != 0)
        return result;
    if (const auto result = exerciseLoopTempo(root, audio); result != 0)
        return result;
    if (const auto result = exerciseClipGainEnvelope(root, audio); result != 0)
        return result;
    if (const auto result = exerciseClipNormalization(); result != 0)
        return result;
    if (const auto result = exerciseClipProperties(audio); result != 0)
        return result;
    if (const auto result = exerciseOfflineFxTake(root, audio); result != 0)
        return result;
    if (const auto result = exerciseMidiNoteTools(root); result != 0)
        return result;
    if (const auto result = exerciseDrumCycles(root); result != 0) return result;
    if (const auto result = exerciseLinkedMidi(root); result != 0)
        return result;
    if (const auto result = exerciseReusableSection(root, audio); result != 0)
        return result;
    if (const auto result = exerciseTransientSlices(); result != 0)
        return result;
    if (const auto result = exerciseWaveformRepair(); result != 0)
        return result;
    if (const auto result = exerciseWaveformEditor(root); result != 0)
        return result;
    if (const auto result = exerciseSpectralRepair(root); result != 0)
        return result;
    if (const auto result = exerciseCompoundAudio(root); result != 0)
        return result;
    if (const auto result = exerciseMixedTempoSection(audio); result != 0)
        return result;
    if (const auto result = exerciseChords(root); result != 0)
        return result;
    if (const auto result = exerciseBounce(); result != 0)
        return result;
    if (const auto result = exerciseSelectedRender(root); result != 0)
        return result;
    if (const auto result = exerciseLooperGroup(); result != 0)
        return result;
    if (const auto result = exerciseLooper(); result != 0)
        return result;
    if (const auto result = exerciseAutoLooper(root); result != 0)
        return result;
    if (const auto result = exerciseAutoLooperOverdubs(); result != 0)
        return result;
    if (const auto result = exerciseAutoLooperPerformanceCountIn(root); result != 0)
        return result;
    if (const auto result = exerciseIndependentLooperClick(); result != 0)
        return result;
    if (const auto result = exerciseAutoLooperCleanup(root); result != 0)
        return result;
    if (const auto result = exerciseIndependentAutoLooper(root); result != 0)
        return result;
    if (const auto result = exerciseQueuedAutoLooper(root); result != 0)
        return result;
    if (const auto result = exerciseOverrideTrack(root); result != 0)
        return result;
    if (const auto result = exerciseAutomationTargets(root); result != 0) return result;
    if (const auto result = exerciseLibraryHandoff(root); result != 0)
        return result;
    if (const auto result = exerciseEffectAutomation(root, audio); result != 0)
        return result;
    if (const auto result = exerciseVcaGroups(root); result != 0) return result;
    if (const auto result = exerciseHostMacros(root); result != 0)
        return result;
    if (const auto result = exerciseHostModulation(root); result != 0)
        return result;
    if (const auto result = exerciseSelectedTrackImport(root); result != 0)
        return result;
    if (const auto result = exerciseExchangeMigration(root); result != 0)
        return result;
    {
        const auto groupSession = std::make_unique<Session>();
        auto& group = *groupSession;
        if (group.addTrack({}, false, true) != 0 || group.importAudio(audio, 0).isNotEmpty() ||
            group.importAudio(audio, 0).isNotEmpty() || group.importAudio(audio, 0).isNotEmpty())
            return 344;
        const auto project = group.arrangement();
        const auto bus = project.tracks[0].id;
        if (!group.setTrackOutput(project.tracks[1].id, bus) || !group.setTrackOutput(project.tracks[2].id, bus) ||
            group.setTrackOutput(bus, project.tracks[1].id) || group.appendAudio(audio, 0).isEmpty())
            return 345;
        auto gain = project.tracks[0].mix;
        gain.gain = 0.5f;
        group.setTrackMix(0, gain);
        auto direct = project.tracks[3].mix;
        direct.gain = 0.2f;
        group.setTrackMix(3, direct);
        juce::AudioBuffer<float> block(2, 512);
        const auto sample = [&] {
            Mixer mixer(rate, 4);
            mixer.render(group.arrangement(), block.getArrayOfWritePointers(), 2, 512, 0);
            return block.getSample(0, 100);
        };
        if (!near(sample(), 0.60))
            return 346;
        gain.solo = true;
        group.setTrackMix(0, gain);
        if (!near(sample(), 0.50))
            return 347;
        gain.solo = false;
        gain.muted = true;
        group.setTrackMix(0, gain);
        if (!near(sample(), 0.10))
            return 348;
        auto sender = group.arrangement().tracks[3];
        sender.sends[1] = {bus, 0.5f};
        if (!group.setTrackSettings(3, sender) || !near(sample(), 0.10))
            return 747;
        gain.muted = false;
        group.setTrackMix(0, gain);
        if (!near(sample(), 0.625)) return 748;
        gain.solo = true;
        group.setTrackMix(0, gain);
        if (!near(sample(), 0.525)) return 749;
        sender.mix.effectsEnabled = false;
        if (!group.setTrackSettings(3, sender) || !near(sample(), 0.50)) return 750;
        sender.mix.effectsEnabled = true;
        if (!group.setTrackSettings(3, sender)) return 751;
        gain.solo = false;
        gain.muted = true;
        group.setTrackMix(0, gain);
        const auto file = root.getChildFile("Group Routing").getChildFile("Project.mydaw");
        Session reopened;
        if (group.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
            reopened.arrangement().tracks[1].outputGroup != bus || !reopened.arrangement().tracks[0].isGroup ||
            reopened.arrangement().tracks[3].sends[1] != BusSend{bus, 0.5f} ||
            !reopened.removeTrack(0) || !reopened.arrangement().tracks.front().outputGroup.isNull() ||
            !reopened.arrangement().tracks[2].sends[1].bus.isNull() ||
            !reopened.undo() || reopened.arrangement().tracks[1].outputGroup != bus ||
            reopened.arrangement().tracks[3].sends[1] != BusSend{bus, 0.5f})
            return 349;
        juce::File groupStemFolder;
        if (group.exportStems(root, bus, {}, 48000, 24, groupStemFolder).isNotEmpty())
            return 350;
        const std::unique_ptr<juce::AudioFormatReader> reader(
            wavFixture.createReaderFor(groupStemFolder.getChildFile("01 Group 1.wav").createInputStream().release(), true));
        if (!reader || !reader->read(&block, 0, 512, 0, true, true) || !near(block.getSample(0, 100), 0.525))
            return 351;
        gain.muted = false;
        gain.solo = true;
        group.setTrackMix(0, gain);
        sender.mix.pan = 1;
        if (!group.setTrackSettings(3, sender) || !near(sample(), 0.5))
            return 1081;
        sender.sends[1].point = BusSend::Point::postFader;
        if (!group.setTrackSettings(3, sender) || !near(sample(), 0.525)) return 1082;
        sender.sends[1].point = BusSend::Point::preFader;
        sender.mix.gain = 0;
        if (!group.setTrackSettings(3, sender) || !near(sample(), 0.625)) return 1083;
        const auto flexible = file.getSiblingFile("Flexible.udaw");
        if (group.saveProject(flexible).isNotEmpty() || reopened.openProject(flexible).isNotEmpty() ||
            reopened.arrangement().tracks[3].sends[1] != sender.sends[1])
            return 1084;
        if (group.exportStems(root, bus, {}, 48000, 24, groupStemFolder).isNotEmpty()) return 1085;
        const std::unique_ptr<juce::AudioFormatReader> preFaderReader(
            wavFixture.createReaderFor(groupStemFolder.getChildFile("01 Group 1.wav").createInputStream().release(), true));
        if (!preFaderReader || !preFaderReader->read(&block, 0, 512, 0, true, true) || !near(block.getSample(0, 100), 0.625))
            return 1086;
        const auto before = group.arrangement();
        auto routes = before.tracks;
        routes[3].outputGroup = bus;
        routes[3].sends[1].point = BusSend::Point::postFader;
        routes[3].dynamicsKey = routes[1].id;
        if (group.applyRoutingMatrix(routes, before.revision + 1) || !group.applyRoutingMatrix(routes, before.revision))
            return 1185;
        const auto after = group.arrangement();
        if (after.tracks[3].outputGroup != bus || after.tracks[3].dynamicsKey != routes[1].id ||
            after.tracks[3].sends[1].point != BusSend::Point::postFader ||
            !group.undo() || group.arrangement().tracks[3].sends != before.tracks[3].sends)
            return 1186;
        routes[3].sends[0] = routes[3].sends[1];
        if (group.applyRoutingMatrix(routes, group.revision())) return 1187;
        auto cues = group.arrangement();
        cues.tracks[3].cueSends[0] = {0.36f, -0.3f};
        const CueMasters masters {0.75f, 1};
        if (!group.setCueMixes(cues.tracks, masters, cues.revision)) return 1213;
        const auto cueFile = file.getSiblingFile("Cue mixes.udaw");
        if (group.saveProject(cueFile).isNotEmpty() || reopened.openProject(cueFile).isNotEmpty() ||
            reopened.arrangement().cueMasters != masters ||
            reopened.arrangement().tracks[3].cueSends != cues.tracks[3].cueSends) return 1214;
    }
    {
        Session ducking;
        if (ducking.importAudio(audio, 0).isNotEmpty() || ducking.importAudio(audio, 0.20).isNotEmpty()) return 1087;
        const auto project = ducking.arrangement();
        const auto key = project.tracks[1].id;
        auto programme = project.tracks[0];
        programme.dynamicsKey = key;
        programme.mix.dynamics.quick = false;
        programme.mix.dynamics[DynamicsProcessor::compressor].parameters = {-24, 12, 1, 10, 0};
        if (!ducking.setTrackSettings(0, programme)) return 1088;
        auto silentKey = project.tracks[1].mix;
        silentKey.muted = true;
        ducking.setTrackMix(1, silentKey);
        juce::AudioBuffer<float> result(2, 16384);
        Mixer mixer(rate, 2);
        mixer.render(ducking.arrangement(), result.getArrayOfWritePointers(), 2, result.getNumSamples(), 0);
        if (!near(result.getSample(0, 4096), 0.5) || result.getSample(0, 15800) > 0.13f) return 1089;
        const auto file = root.getChildFile("Ducking").getChildFile("Project.udaw");
        Session reopened;
        if (ducking.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
            reopened.arrangement().tracks[0].dynamicsKey != key || !reopened.removeTrack(1) ||
            !reopened.arrangement().tracks[0].dynamicsKey.isNull() || !reopened.undo() ||
            reopened.arrangement().tracks[0].dynamicsKey != key)
            return 1090;
    }
    {
        const auto faderSession = std::make_unique<Session>();
        auto& faders = *faderSession;
        if (faders.importAudio(audio, 0).isNotEmpty() || faders.writeFader(0, 0.25f, true))
            return 338;
        faders.setFaderWrite(true);
        faders.seek(0.20);
        faders.togglePlayback();
        juce::AudioBuffer<float> samples(2, 4800);
        if (!faders.writeFader(0, 0.25f, true))
            return 339;
        tick(faders, samples, 4800);
        if (!faders.writeFader(0, 0.75f, false))
            return 340;
        tick(faders, samples, 480);
        const auto points = faders.arrangement().tracks.front().automation.front();
        if (points.size() != 3 || !near(points[1].time, 0.20) || !near(points[2].time, 0.30) ||
            !near(samples.getSample(0, 240), 0.375))
            return 341;
        faders.stop();
        if (!faders.undo() || !faders.arrangement().tracks.front().automation.front().empty() || !faders.redo())
            return 342;
        const auto file = root.getChildFile("Fader moves").getChildFile("Project.mydaw");
        Session reopened;
        if (faders.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
            reopened.arrangement().tracks.front().automation.front() != points || reopened.faderWriteEnabled())
            return 343;
    }
    if (const auto result = runAudioImportTest(lossless); result != 0)
        return result;
    {
        Session rendering;
        if (rendering.importAudio(audio, 0).isNotEmpty() || rendering.importAudio(audio, 0).isNotEmpty()) return 1091;
        using Item = Session::RenderQueueItem;
        const std::vector<Item> jobs {{"Verse", {0, 0.25}, true, false}, {"Verse", {0.25, 0.75}, true, true}};
        Session::RenderQueueRequest queue;
        if (rendering.prepareRenderQueue(queue, root, jobs, 48000, 24).isNotEmpty() ||
            queue.run().isNotEmpty() || queue.completed != 3)
            return 1092;
        const auto samples = [&wavFixture](const juce::File& file) -> int64_t {
            const std::unique_ptr<juce::AudioFormatReader> result(wavFixture.createReaderFor(file.createInputStream().release(), true));
            return result ? result->lengthInSamples : 0;
        };
        if (samples(queue.exported.getChildFile("01 Verse - Mix.wav")) != 12000 ||
            samples(queue.exported.getChildFile("02 Verse - Mix.wav")) != 24000 ||
            queue.exported.getChildFile("02 Verse - Stems").findChildFiles(juce::File::findFiles, false, "*.wav").size() != 2)
            return 1093;
        const auto first = queue.exported;
        if (queue.run([](double progress, ExportPhase) { return progress < 1.0 / 3.0; }) != "Export cancelled." ||
            queue.completed != 1 || queue.exported == first ||
            !queue.exported.getChildFile("01 Verse - Mix.wav").existsAsFile() ||
            queue.exported.getChildFile("02 Verse - Mix.wav").existsAsFile())
            return 1094;
        const auto track = rendering.arrangement().tracks.front().id;
        const studio::RenderQueuePreset preset {48000, 24, {true, -16, -2}, {{"One track", {0, 0.75}, true, true, {track}}}};
        const auto presetFile = root.getChildFile("One track.udaw-render");
        if (!preset.save(presetFile)) return 1180;
        const auto loaded = studio::RenderQueuePreset::load(presetFile);
        if (!loaded || loaded->rate != preset.rate || loaded->checks.loudness != -16 ||
            loaded->checks.peak != -2 || loaded->jobs.size() != 1 || loaded->jobs.front().tracks != std::vector{track})
            return 1181;
        if (rendering.prepareRenderQueue(queue, root, loaded->jobs, loaded->rate, loaded->bits, loaded->checks).isNotEmpty() ||
            queue.run().isNotEmpty() || queue.completed != 2 ||
            queue.exported.getChildFile("01 One track - Stems").findChildFiles(juce::File::findFiles, false, "*.wav").size() != 1)
            return 1182;
        const auto report = queue.exported.getChildFile("Render report.txt").loadFileAsString();
        if (!report.contains("01 One track - Mix.wav") || !report.contains("Integrated:") || !report.contains("True peak (4x)"))
            return 1183;
        juce::AudioBuffer<float> tone(2, 2000);
        const auto measure = [&](double hz, float amplitude) {
            studio::StereoLoudnessMeter meter(48000);
            for (int offset = 0; offset < 48000; offset += tone.getNumSamples())
            {
                for (int sample = 0; sample < tone.getNumSamples(); ++sample)
                {
                    const auto value = amplitude * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * hz *
                        (offset + sample) / 48000 + juce::MathConstants<double>::pi / 4));
                    tone.setSample(0, sample, value);
                    tone.setSample(1, sample, value);
                }
                meter.add(tone, tone.getNumSamples());
            }
            return meter.finish();
        };
        const auto nominal = measure(1000, 0.1f);
        const auto interSample = measure(12000, 1.0f);
        if (!nominal.integrated || std::abs(*nominal.integrated + 20) > 0.15 ||
            std::abs(nominal.truePeak + 20) > 0.15 || std::abs(interSample.truePeak) > 0.35)
            return 1184;
    }
    {
        const auto equalizerSession = std::make_unique<Session>();
        auto& equalized = *equalizerSession;
        if (equalized.importAudio(audio, 0).isNotEmpty())
            return 170;
        MixSettings track, master;
        track.eq = -2;
        track.graphicEq.enabled = true;
        track.graphicEq.gains.front() = -6;
        master.graphicEq.gains.back() = 3;
        equalized.setTrackMix(0, track);
        equalized.setMasterMix(master);
        const auto file = root.getChildFile("Graphic EQ").getChildFile("Project.mydaw");
        Session reopened;
        if (equalized.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
            reopened.arrangement().tracks.front().mix != track || reopened.arrangement().master.mix != master)
            return 171;
        if (!reopened.undo() || reopened.arrangement().master.mix != MixSettings{} ||
            reopened.arrangement().tracks.front().mix != track || !reopened.redo() ||
            reopened.arrangement().master.mix != master)
            return 172;
    }
    {
        constexpr auto master = Session::masterAutomationRow;
        constexpr auto gain = AutomationParameter::gain, balance = AutomationParameter::balance;
        const auto fixture = std::make_unique<Session>();
        auto& studio = *fixture;
        if (studio.importAudio(audio, 0).isNotEmpty() || studio.addAutomationLane(-1, gain) ||
            studio.addAutomationLane(master, AutomationParameter::tone) ||
            !studio.addAutomationLane(master, gain) || !studio.addAutomationLane(master, balance) ||
            !studio.editAutomation(master, gain, 0, 0.5f) || !studio.editAutomation(master, balance, 0, -1.f) ||
            !studio.setAutomationVisibility(master, automationLaneBit(gain), Session::masterAutomationBits))
            return 4271;
        const auto file = root.getChildFile("Master automation").getChildFile("Project.mydaw");
        const auto reopened = std::make_unique<Session>();
        if (studio.saveProject(file).isNotEmpty() || reopened->openProject(file).isNotEmpty()) return 4272;
        const auto restored = reopened->arrangement();
        if (restored.master.automation != studio.arrangement().master.automation ||
            restored.master.automationVisibility != automationLaneBit(gain) ||
            restored.master.hiddenAutomationLanes != automationLaneBit(balance)) return 4273;
        juce::AudioBuffer<float> result(2, 512);
        Mixer mixer(rate, 1);
        mixer.render(restored, result.getArrayOfWritePointers(), 2, result.getNumSamples(), 24000);
        if (!near(result.getSample(0, 256), 0.25) || !near(result.getSample(1, 256), 0)) return 4274;
        const auto mix = root.getChildFile("Master automation.wav");
        if (reopened->exportWav(mix, 48000, 32).isNotEmpty()) return 4275;
        const std::unique_ptr<juce::AudioFormatReader> reader(wavFixture.createReaderFor(mix.createInputStream().release(), true));
        if (!reader || !reader->read(&result, 0, result.getNumSamples(), 24000, true, true) ||
            !near(result.getSample(0, 256), 0.25) || !near(result.getSample(1, 256), 0)) return 4276;
        if (!reopened->removeAutomationLane(master, balance, automationLaneBit(gain)) ||
            !reopened->masterAutomationPoints(balance).empty() || !reopened->undo() ||
            reopened->masterAutomationPoints(balance) != restored.master.automation[1] || !reopened->redo() ||
            !reopened->masterAutomationPoints(balance).empty()) return 4277;
    }
    {
        const auto dropSession = std::make_unique<Session>();
        auto& drops = *dropSession;
        if (drops.importAudio(audio, 0).isNotEmpty() || drops.addTrack() != 1 ||
            drops.appendAudio(audio, 1).isNotEmpty() || drops.appendAudio(audio, 1).isNotEmpty())
            return 163;
        const auto before = drops.snapshot();
        auto moved = before.front();
        moved.track = 1;
        moved.start = 0.5;
        for (const auto action : {ClipDropAction::push, ClipDropAction::insertAfter, ClipDropAction::replace})
        {
            const auto adjustment = action == ClipDropAction::insertAfter ? 0.5 : action == ClipDropAction::replace ? -0.5 : 0.0;
            if (!drops.applyClipDrop({{0, moved}}, action, 1, adjustment, drops.revision()))
                return 164;
            const auto result = drops.snapshot();
            if (result.front().track != 1 || result.front().start != moved.start + adjustment)
                return 165;
            if (action == ClipDropAction::push && (result[1].start != 1.5 || result[2].start != 2.5))
                return 166;
            if (action == ClipDropAction::insertAfter && (result[1].start != 0 || result[2].start != 2))
                return 167;
            if (action == ClipDropAction::replace && (result.size() != 2 || result[1] != before[2]))
                return 168;
            if (!drops.undo() || drops.snapshot() != before)
                return 169;
        }
    }
    const auto editingProject = std::make_unique<Session>();
    auto& editing = *editingProject;
    if (editing.importAudio(audio, 0).isNotEmpty() || editing.appendAudio(audio, 0).isNotEmpty())
        return 123;
    auto first = editing.snapshot().front();
    auto second = editing.snapshot().back();
    second.start = 0.75;
    if (!editing.editClips({{1, second}}) || !editing.crossfade(0, 1))
        return 124;
    auto items = editing.snapshot();
    if (!near(items[0].fadeOut, 0.25) || !near(items[1].fadeIn, 0.25))
        return 125;
    juce::AudioBuffer<float> output(2, 960);
    Mixer mix(rate, 1);
    mix.render(editing.arrangement(), output.getArrayOfWritePointers(), 2, 960, 42000);
    if (!near(output.getSample(0, 0), 0.5) || !near(output.getSample(1, 959), 0.5))
        return 126;
    if (!editing.editAutomation(0, AutomationParameter::gain, 0, 0.5f) ||
        !editing.editAutomation(0, AutomationParameter::gain, 1, 1.5f) ||
        !editing.editAutomation(0, AutomationParameter::balance, 0, -0.5f))
        return 127;
    mix.render(editing.arrangement(), output.getArrayOfWritePointers(), 2, 960, 24000);
    if (!near(output.getSample(0, 0), 0.5) || !near(output.getSample(1, 0), 0.25))
        return 128;
    {
        auto shaped = editing.arrangement();
        auto& lane = shaped.tracks.front().automationLanes.front();
        lane.shape = AutomationShape::stepped;
        mix.render(shaped, output.getArrayOfWritePointers(), 2, 960, 12000);
        if (!near(output.getSample(0, 0), 0.25))
            return 128;
        lane.shape = AutomationShape::smooth;
        mix.render(shaped, output.getArrayOfWritePointers(), 2, 960, 12000);
        if (!near(output.getSample(0, 0), 0.328125))
            return 128;
        lane.bypassed = true;
        mix.render(shaped, output.getArrayOfWritePointers(), 2, 960, 12000);
        if (!near(output.getSample(0, 0), 0.5))
            return 128;
    }
    editing.setRange({0.25, 0.5});
    editing.setMarker({"Verse", 0.25, 0.5});
    editing.setTrackColour(0, 42);
    editing.setLoopEnabled(true);
    editing.seek(0.49);
    editing.togglePlayback();
    tick(editing, output, 960);
    if (!near(editing.position(), 0.26) || !editing.isPlaying() ||
        !near(output.getSample(0, 480), 0.375))
        return 129;
    editing.stop();
    if (editing.freezeTrack(0).isNotEmpty())
        return 130;
    const auto frozen = editing.arrangement();
    if (!frozen.tracks.front().frozen || frozen.clips.back().lane != Clip::frozenLane || editing.removeClips({0}, RippleMode::off))
        return 131;
    mix.render(frozen, output.getArrayOfWritePointers(), 2, 960, 24000);
    if (!near(output.getSample(0, 0), 0.5) || !near(output.getSample(1, 0), 0.25))
        return 132;
    const auto projectFile = root.getChildFile("Saved").getChildFile("Project.mydaw");
    const auto autosave = root.getChildFile("Recovery").getChildFile("Autosave.mydaw");
    ProjectView view;
    view.loop = true;
    if (editing.saveProject(autosave, true, view, nullptr, projectFile).isNotEmpty())
        return 133;
    const auto restoredProject = std::make_unique<Session>();
    auto& restored = *restoredProject;
    ProjectLoadInfo info;
    if (restored.openProject(autosave, &info).isNotEmpty() || info.recoveryTarget != projectFile ||
        projectFile.existsAsFile() || !restored.loopEnabled() || info.historyIncomplete ||
        restored.arrangement().markers != frozen.markers || restored.arrangement().range != frozen.range ||
        restored.arrangement().tracks.front().colourPreset != 42 || !restored.unfreezeTrack(0) ||
        restored.snapshot().size() != 2 || !restored.undo() || !restored.arrangement().tracks.front().frozen)
        return 134;
    const auto audioFiles = Session::projectAudioFiles(autosave);
    if (!audioFiles.contains(first.source->id))
        return 135;
    const auto original = audioFiles.at(first.source->id);
    if (original.getFileName() != audio.getFileName() || !original.existsAsFile())
        return 135;

    const auto bulkProject = std::make_unique<Session>();
    auto& bulk = *bulkProject;
    if (bulk.importAudio(audio, 1).isNotEmpty() || bulk.appendAudio(audio, 0).isNotEmpty() ||
        bulk.importAudio(audio, 3).isNotEmpty())
        return 136;
    auto clips = bulk.snapshot();
    clips[1].start = 2.5;
    clips[2].start = 4;
    if (!bulk.editClips({{1, clips[1]}, {2, clips[2]}}) || !bulk.removeClips({0, 1}, RippleMode::allTracks) ||
        bulk.snapshot().size() != 1 || !near(bulk.snapshot().front().start, 2) ||
        !bulk.undo() || bulk.snapshot().size() != 3)
        return 137;
    std::vector<int> pasted;
    if (bulk.pasteClips({clips[1], clips[2]}, 0, 0, pasted).isNotEmpty() || pasted.size() != 2 ||
        !near(bulk.snapshot().back().start, 1.5) || bulk.snapshot().back().track != 1)
        return 138;

    const auto captureProject = std::make_unique<Session>();
    auto& capture = *captureProject;
    if (capture.importAudio(audio, 0).isNotEmpty())
        return 139;
    auto routed = capture.arrangement().tracks.front();
    routed.recordingOffset = 0.005;
    routed.monitor = true;
    if (!capture.setTrackSettings(0, routed))
        return 140;
    auto input = std::make_shared<TestInput>();
    std::vector<RecordRoute> routes {{0, 0, input}};
    capture.setMonitoring(routes);
    tick(capture, output, 480);
    if (!near(output.getSample(0, 100), 0.25))
        return 141;
    capture.setMonitoring({});
    {
        const auto project = root.getChildFile("Recording Range").getChildFile("Project.mydaw");
        auto tinyRange = std::make_unique<Session>();
        tinyRange->addTrack();
        if (tinyRange->saveProject(project, true).isNotEmpty()) return 142;
        auto manifest = juce::JSON::parse(project);
        if (!manifest.isObject()) return 142;
        manifest.getDynamicObject()->setProperty("rangeStart", 0.2);
        manifest.getDynamicObject()->setProperty("rangeEnd", 0.2 + 0.000001);
        if (!project.replaceWithText(juce::JSON::toString(manifest)) || tinyRange->openProject(project).isNotEmpty()) return 142;
        tinyRange->setLoopEnabled(true);
        if (!tinyRange->record(routes, 0).contains("at least one audio frame") || tinyRange->hasRecording()) return 142;
    }
    capture.setRange({0.2, 0.25});
    capture.setPunchEnabled(true);
    if (capture.record(routes, 0).isNotEmpty())
        return 142;
    for (int i = 0; i < 9; ++i) tick(capture, output, 480);
    int track = -1;
    if (capture.isRecording() || capture.finishRecording(track).isNotEmpty() || track != 0)
        return 143;
    items = capture.snapshot();
    if (items.size() != 3 || !near(items.back().start, 0.205) || !near(items.back().end(), 0.25) ||
        !capture.undo() || capture.snapshot().size() != 1)
        return 144;
    routed.recordingOffset = 0;
    capture.setTrackSettings(0, routed);
    capture.setPunchEnabled(false);
    capture.setLoopEnabled(true);
    if (capture.record(routes, 0).isNotEmpty())
        return 145;
    for (int i = 0; i < 15; ++i) tick(capture, output, 480);
    capture.requestRecordingStop();
    tick(capture, output, 480);
    if (capture.finishRecording(track).isNotEmpty())
        return 146;
    items = capture.snapshot();
    if (items.size() != 4 || items[1].lane != 1 || items.back().lane != 3 ||
        !near(items.back().start, 0.2) || !near(items.back().end(), 0.25))
        return 147;
    capture.auditionTake(0, 2);
    capture.seek(0.21);
    capture.togglePlayback();
    tick(capture, output, 480);
    if (!near(output.getSample(0, 100), 0.25))
        return 148;
    capture.stop();
    if (!capture.compTake(2, {0.21, 0.23}))
        return 149;
    items = capture.snapshot();
    if (items.size() != 6 || items.back().lane != 0 || !near(items.back().start, 0.21) ||
        !near(items.back().end(), 0.23) || !capture.undo() || capture.snapshot().size() != 4)
        return 150;

    const auto distinctProject = std::make_unique<Session>();
    auto& distinct = *distinctProject;
    constexpr ProjectAudioRates rates {48000, 96000, 44100, 16};
    if (!distinct.setAudioRates(rates) || distinct.addTrack() != 0)
        return 152;
    distinct.setRange({0.2, 0.25});
    distinct.setPunchEnabled(true);
    if (distinct.record(routes, 0).isNotEmpty())
        return 153;
    distinct.setMonitoring(routes);
    tick(distinct, output, 480);
    if (input->lastReadRate != 96000)
        return 154;
    for (int i = 1; i < 9; ++i) tick(distinct, output, 480);
    if (distinct.finishRecording(track).isNotEmpty() || track != 0)
        return 154;
    const auto take = distinct.snapshot().front();
    if (!near(take.start, 0.2) || !near(take.end(), 0.25) || take.source->rate != 96000 ||
        take.source->samples.getNumSamples() != 4800 || take.source->bitDepth != 16 || take.source->floatingPoint)
        return 155;

    const auto ratedProject = root.getChildFile("Rates").getChildFile("Project.mydaw");
    const auto mixFile = root.getChildFile("Export.wav");
    view.showMixer = true;
    view.showMasterEq = true;
    view.clickSettings = {2, 50, true};
    if (distinct.saveProject(ratedProject, true, view).isNotEmpty() || restored.openProject(ratedProject, &info).isNotEmpty() ||
        restored.audioRates() != rates || !info.view.showMixer || !info.view.showMasterEq || info.view.clickSettings != view.clickSettings ||
        restored.snapshot().front().source->rate != 96000 || restored.snapshot().front().source->bitDepth != 16 ||
        restored.snapshot().front().source->floatingPoint)
        return 156;
    if (restored.exportWav(mixFile).isNotEmpty())
        return 157;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> mixReader(wav.createReaderFor(mixFile.createInputStream().release(), true));
    if (!mixReader || mixReader->sampleRate != 44100 || mixReader->bitsPerSample != 24 ||
        mixReader->lengthInSamples != 11025 || !mixReader->read(&output, 0, 480, 9300, true, true) ||
        !near(output.getSample(0, 300), 0.25))
        return 158;
    mixReader.reset();
    if (restored.exportWav(mixFile, 192000, 32).isNotEmpty())
        return 159;
    mixReader.reset(wav.createReaderFor(mixFile.createInputStream().release(), true));
    if (!mixReader || mixReader->sampleRate != 192000 || !mixReader->usesFloatingPointData ||
        mixReader->lengthInSamples != 48000)
        return 160;
    {
        const auto flacFile = root.getChildFile("Mix.flac");
        Session::ExportRequest flacExport;
        if (restored.prepareExport(flacExport, flacFile, 48000, 24, ExportFormat::flac).isNotEmpty() || flacExport.run().isNotEmpty())
            return 332;
        juce::FlacAudioFormat format;
        const std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(flacFile.createInputStream().release(), true));
        if (!reader || reader->sampleRate != 48000 || reader->bitsPerSample != 24 || reader->lengthInSamples != 12000)
            return 333;
       #if JUCE_WINDOWS
        const auto mp3File = root.getChildFile("Mix.mp3");
        Session::ExportRequest mp3;
        bool encoded = false;
        if (restored.prepareExport(mp3, mp3File, 44100, 24, ExportFormat::mp3).isNotEmpty())
            return 334;
        const auto error = mp3.run([&](double, ExportPhase phase) {
            encoded |= phase == ExportPhase::encoding;
            return true;
        });
        if (error.isNotEmpty())
        {
            std::cerr << error << std::endl;
            return 335;
        }
        AudioSource decoded;
        if (!encoded || AudioFileFormats::decodeFallback(mp3File, 20000000, decoded).isNotEmpty() ||
            decoded.rate != 44100 || decoded.samples.getNumChannels() != 2 ||
            decoded.samples.getMagnitude(0, 0, decoded.samples.getNumSamples()) < 0.05f)
            return 336;
       #endif
    }
    {
        SongMetadata tags;
        tags.set(SongField::title, juce::String(L"R\u00eave d'hiver"));
        tags.projectKey = {9, 1};
        tags.set(SongField::artist, "The Trio");
        tags.set(SongField::album, "Workshop");
        tags.set(SongField::year, "2026");
        tags.set(SongField::track, "2");
        tags.set(SongField::genre, "Jazz");
        tags.set(SongField::version, "Acoustic mix");
        tags.set(SongField::comments, "Export comment");
        if (!restored.updateProjectSettings("Private memo", false, tags)) return 420;
        const auto file = root.getChildFile("Tagged Project").getChildFile("Project.udaw");
        Session reopened;
        if (restored.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
            reopened.projectSongMetadata() != tags || reopened.projectMemo() != "Private memo")
            return 421;
        auto overrides = tags;
        overrides.set(SongField::title, "Export title");
        for (const auto format : {ExportFormat::wav, ExportFormat::flac, ExportFormat::aiff,
                                  ExportFormat::vorbis, ExportFormat::mp3})
        {
           #if !JUCE_WINDOWS
            if (format == ExportFormat::mp3) continue;
           #endif
           #if !JUCE_USE_OGGVORBIS
            if (format == ExportFormat::vorbis) continue;
           #endif
            const auto target = root.getChildFile(juce::String("Metadata") + AudioFileFormats::exportExtension(format));
            Session::ExportRequest request;
            const auto overrideTags = format == ExportFormat::mp3 ? std::optional{overrides} : std::nullopt;
            auto error = reopened.prepareExport(request, target, 48000, 24, format, false, {}, {}, overrideTags);
            if (error.isEmpty()) error = request.run();
            if (error.isNotEmpty())
            {
                std::cerr << target.getFileExtension() << ": " << error << std::endl;
                return 422;
            }
            juce::MemoryBlock data;
            if (!target.loadFileAsData(data)) return 423;
            const auto contains = [&](const juce::String& value) {
                const std::string_view bytes(static_cast<const char*>(data.getData()), data.getSize());
                if (bytes.find(value.toRawUTF8()) != std::string_view::npos) return true;
                juce::MemoryOutputStream utf16;
                for (auto unit = value.toUTF16().getAddress(); *unit != 0; ++unit)
                    utf16.writeShort(static_cast<short>(*unit));
                return bytes.find(std::string_view(static_cast<const char*>(utf16.getData()), utf16.getDataSize())) != std::string_view::npos;
            };
            const auto& expected = overrideTags ? *overrideTags : tags;
            for (size_t i = 0; i < SongMetadata::fields.size(); ++i)
                if (!contains(expected[static_cast<SongField>(i)])) return 424;
            if (contains("Private memo") || reopened.projectSongMetadata() != tags) return 425;
        }
    }
    {
        if (distinct.addTrack() != 1)
            return 251;
        int secondClip = -1;
        if (distinct.pasteClip(take, 1, 0.26, secondClip).isNotEmpty())
            return 252;
        distinct.renameTrack(0, "First");
        distinct.renameTrack(1, "Second");
        auto stemMix = distinct.arrangement().tracks[0].mix;
        stemMix.muted = true;
        stemMix.pan = 1;
        distinct.setTrackMix(0, stemMix);
        distinct.setMasterMute(true);
        juce::File stems;
        if (distinct.exportStems(root, std::nullopt, {0.22, 0.30}, 44100, 32, stems).isNotEmpty())
            return 253;
        const auto stemReader = [&](const char* name) {
            return std::unique_ptr<juce::AudioFormatReader>(
                wav.createReaderFor(stems.getChildFile(name).createInputStream().release(), true));
        };
        auto firstStem = stemReader("01 First.wav");
        auto nextStem = stemReader("02 Second.wav");
        if (!firstStem || !nextStem || firstStem->lengthInSamples != 3528 || nextStem->lengthInSamples != 3528 ||
            !firstStem->read(&output, 0, 480, 0, true, true) || !near(output.getSample(0, 200), 0) ||
            !near(output.getSample(1, 200), 0.25) ||
            !nextStem->read(&output, 0, 480, 0, true, true) || output.getMagnitude(0, 0, 480) != 0 ||
            !nextStem->read(&output, 0, 480, 2400, true, true) || !near(output.getSample(0, 200), 0.25))
            return 254;
        juce::File single;
        if (distinct.exportStems(root, distinct.arrangement().tracks[1].id, {}, 48000, 24, single).isNotEmpty() ||
            single == stems || single.getChildFile("01 First.wav").exists() || !single.getChildFile("02 Second.wav").existsAsFile())
            return 255;
        Session::ExportRequest cancelled;
        if (distinct.prepareExport(cancelled, root, 48000, 24, ExportFormat::wav, true,
                                   distinct.arrangement().tracks.front().id).isNotEmpty() ||
            cancelled.run().isNotEmpty() || !cancelled.exported.isDirectory() ||
            distinct.prepareExport(cancelled, root, 48000, 24, ExportFormat::wav, true).isNotEmpty() ||
            cancelled.tracks != std::vector<size_t>{0, 1})
            return 330;
        const auto foldersBefore = root.findChildFiles(juce::File::findDirectories, false).size();
        double progress = 0;
        const auto stopped = cancelled.run([&](double fraction, ExportPhase) {
            progress = fraction;
            return fraction < 0.60;
        });
        if (stopped != "Export cancelled." || progress < 0.60 || cancelled.exported != juce::File{} ||
            root.findChildFiles(juce::File::findDirectories, false).size() != foldersBefore)
            return 331;
    }

    {
        const auto fadeSession = std::make_unique<Session>();
        const auto reopenedSession = std::make_unique<Session>();
        auto& faded = *fadeSession;
        auto& reopened = *reopenedSession;
        auto source = std::make_shared<AudioSource>();
        source->name = "Fade test";
        source->rate = rate;
        source->samples.setSize(1, static_cast<int>(rate * 4));
        std::fill_n(source->samples.getWritePointer(0), source->samples.getNumSamples(), 0.5f);
        Clip clip {source, 0, 0, 4};
        clip.fadeIn = clip.fadeOut = 3.5;
        int index = -1;
        const auto manifest = root.getChildFile("Fades").getChildFile("Project.mydaw");
        if (faded.pasteClip(clip, 0, 0, index).isNotEmpty() || faded.saveProject(manifest).isNotEmpty() ||
            reopened.openProject(manifest).isNotEmpty())
            return 337;
        const auto mixAt = [](const Arrangement& project, int64_t frame) {
            Mixer mixer(rate, project.tracks.size(), false);
            std::array<float, 2> left {}, right {};
            float* channels[] {left.data(), right.data()};
            mixer.render(project, channels, 2, 2, frame);
            return left;
        };
        const auto sameMix = [&](const Arrangement& a, const Arrangement& b) {
            for (int64_t frame : {23999, 47999, 95999, 143999, 191998})
            {
                const auto original = mixAt(a, frame);
                const auto split = mixAt(b, frame);
                if (!near(original[0], split[0], 1e-6) || !near(original[1], split[1], 1e-6))
                    return false;
            }
            return true;
        };
        const auto beforeSplit = reopened.arrangement();
        if (reopened.split(0, 1) != 1 || !sameMix(beforeSplit, reopened.arrangement()) ||
            reopened.saveProject(manifest).isNotEmpty() || faded.openProject(manifest).isNotEmpty() ||
            !sameMix(beforeSplit, faded.arrangement()) || !faded.undo() || faded.saveProject(manifest).isNotEmpty() ||
            reopened.openProject(manifest).isNotEmpty() || !reopened.redo() || !sameMix(beforeSplit, reopened.arrangement()))
            return 338;

        auto& overrides = faded;
        if (overrides.snapshot().size() != 1)
            return 449;
        const auto dry = overrides.snapshot().front();
        auto changed = dry;
        changed.gain = juce::Decibels::decibelsToGain(Clip::maximumGainDb);
        changed.fadeInShape = FadeShape::slowStart;
        changed.fadeOutShape = FadeShape::fastStart;
        changed.invertedPolarity = true;
        auto invalid = changed;
        invalid.fadeInShape = FadeShape::count;
        if (overrides.editClips({{index, invalid}}) || !overrides.editClips({{index, changed}}) ||
            !overrides.undo() || overrides.snapshot().front() != dry ||
            !overrides.redo() || overrides.snapshot().front() != changed)
            return 450;
        const auto overridden = overrides.arrangement();
        const auto expected = -0.5 * changed.gain * (2.0 / 7) * (2.0 / 7) * (6.0 / 7) * (2.0 - 6.0 / 7);
        if (!near(mixAt(overridden, 48000)[0], expected) ||
            overrides.split(index, 1) != 1 || !sameMix(overridden, overrides.arrangement()) ||
            overrides.saveProject(manifest).isNotEmpty() || reopened.openProject(manifest).isNotEmpty())
            return 451;
        const auto pieces = reopened.snapshot();
        if (pieces.size() != 2 || !sameMix(overridden, reopened.arrangement()) ||
            std::any_of(pieces.begin(), pieces.end(), [&](const Clip& piece) {
                return piece.gain != changed.gain || piece.fadeInShape != changed.fadeInShape ||
                       piece.fadeOutShape != changed.fadeOutShape || !piece.invertedPolarity;
            }) ||
            !reopened.undo() || reopened.snapshot().size() != 1 || !sameMix(overridden, reopened.arrangement()) ||
            !reopened.undo() || !near(mixAt(reopened.arrangement(), 48000)[0], 0.5 * (2.0 / 7) * (6.0 / 7)))
            return 452;
        if (reopened.saveProject(manifest).isNotEmpty() || faded.openProject(manifest).isNotEmpty() ||
            faded.snapshot().size() != 1 || faded.snapshot().front().gain != dry.gain ||
            !faded.redo() || faded.snapshot().size() != 1 || faded.snapshot().front().gain != changed.gain ||
            !sameMix(overridden, faded.arrangement()))
            return 453;
    }

    if (!restored.setAudioRates({96000, 96000, 0}) || restored.playbackDeviceRate() != 48000 || restored.sampleRate() != 96000)
        return 161;
    restored.setLoopEnabled(false);
    restored.seek(0.21);
    restored.togglePlayback();
    tick(restored, output, 960);
    return near(restored.position(), 0.23) && near(output.getSample(0, 500), 0.25) ? 0 : 162;
}
}
