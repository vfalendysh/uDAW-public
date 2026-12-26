#include "WorkflowCases.h"
#include "../../Session.h"
#include "../../DiskRecording.h"
#include "../../SpectralRepair.h"
#include "../../RecordingTools.h"
#include "../../TrackTranscription.h"
#include "../../../Shared/Dsp/PitchEditing.h"
#include "../../Bounce.h"
#include "../../Mixer.h"
#include "../../SoundLibrary.h"
#include "../../GuitarPatches.h"
#include "../../FactoryTrackPatches.h"
#include "../../PluginHost.h"
#include "../../../Shared/Ui/UiLanguage.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>
#include <iostream>
#include <set>
#include <cstdio>
#include <cstring>

namespace workflow_tests
{
int exerciseBounce()
{
    for (bool synth : {false, true})
    {
        Session studio;
        if (studio.addTrack({}, true) != 0 || studio.addTrack({}, false, true) != 1)
            return 230;
        const auto tracks = studio.arrangement().tracks;
        auto instrument = tracks.front();
        if (!studio.setTrackOutput(instrument.id, tracks.back().id))
            return 230;
        auto group = tracks.back().mix;
        group.muted = true;
        studio.setTrackMix(1, group);
        instrument.mix.pan = -0.4f;
        instrument.mix.gain = 0.8f;
        instrument.mix.graphicEq.enabled = true;
        instrument.mix.graphicEq.gains[8] = -5;
        if (synth) instrument.synth = SynthSettings::preset(1);
        auto pattern = std::make_shared<MidiPattern>();
        pattern->notes.push_back({0.25, 1, 57, 99, 1});
        if (!studio.setTrackSettings(0, instrument) || !studio.putMidiClip({juce::Uuid{}, instrument.id, "Lead", 4, 4, pattern}))
            return 231;
        InstrumentBounce dry;
        if (studio.prepareInstrumentBounce(instrument.id, true, dry).isNotEmpty())
            return 232;
        dry.render();
        auto bend = std::make_shared<MidiPattern>();
        bend->controls.push_back({0.25, 0xe0, 127, 127});
        if (!studio.putMidiClip({juce::Uuid{}, instrument.id, "Pitch bend", 4, 4, bend}))
            return 232;
        InstrumentBounce job;
        if (studio.prepareInstrumentBounce(instrument.id, true, job).isNotEmpty())
            return 232;
        job.render();
        if (!dry.source || !job.source || dry.frameCount != job.frameCount)
            return 232;
        juce::AudioBuffer<float> difference(1, 3000);
        difference.copyFrom(0, 0, dry.source->samples, 0, 6500, 3000);
        difference.addFrom(0, 0, job.source->samples, 0, 6500, 3000, -1.0f);
        if (difference.getMagnitude(0, 0, 3000) < 0.01f)
            return 232;
        int destination = -1;
        if (studio.finishInstrumentBounce(job, destination).isNotEmpty() || destination != 1)
            return 233;
        const auto project = studio.arrangement();
        if (!project.tracks.front().mix.muted || project.tracks[1].isMidi ||
            project.tracks[1].outputGroup != tracks.back().id || project.midiClips.front().pattern != pattern ||
            project.clips.front().start != 2 || project.clips.front().source->samples.getNumChannels() != 2 ||
            project.clips.front().source->samples.getMagnitude(0, 6500, 3000) < 0.02f ||
            !studio.undo() || studio.arrangement().tracks.front().mix.muted || !studio.arrangement().clips.empty())
            return 234;
    }
    Session range;
    range.addTrack("Mono recording");
    auto source = std::make_shared<AudioSource>();
    source->name = "Input";
    source->rate = rate;
    source->samples.setSize(1, static_cast<int>(rate));
    juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), 0.1f, source->samples.getNumSamples());
    Session::buildPeaks(*source);
    int clip = -1;
    if (range.pasteClip({source, 0, 0, 1}, 0, 0, clip).isNotEmpty()) return 1175;
    auto settings = range.arrangement().tracks.front();
    settings.mix.gain = 2;
    settings.mix.pan = -1;
    if (!range.setTrackSettings(0, settings)) return 1176;
    InstrumentBounce dry, wet;
    if (range.prepareRangeBounce({0.25, 0.5}, {settings.id}, false, dry).isNotEmpty() ||
        range.prepareRangeBounce({0.25, 0.5}, {settings.id}, true, wet).isNotEmpty())
        return 1177;
    dry.render();
    wet.render();
    if (!dry.source || !wet.source || dry.source->samples.getNumChannels() != 1 || wet.source->samples.getNumChannels() != 2 ||
        dry.source->samples.getNumSamples() != range.sampleRate() * 0.25 ||
        !near(dry.source->samples.getSample(0, 64), 0.1) || !near(wet.source->samples.getSample(0, 64), 0.2) ||
        !near(wet.source->samples.getSample(1, 64), 0))
        return 1178;
    int destination = -1;
    if (range.finishTrackMerge(dry, destination).isNotEmpty() || destination != 1 ||
        range.snapshot().back().start != 0.25 || range.snapshot().front().source != source ||
        range.finishTrackMerge(wet, destination).isEmpty() || !range.undo() || range.snapshot().size() != 1)
        return 1179;
    return 0;
}

int exerciseMixGainTrim(const juce::File& root)
{
    Session studio;
    studio.addTrack("Automated gain");
    auto source = std::make_shared<AudioSource>();
    source->name = "Gain test tone";
    source->rate = rate;
    source->samples.setSize(1, 4800);
    juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), 0.1f, 4800);
    Session::buildPeaks(*source);
    int index = -1;
    Clip clip {source, 0, 0, 0.1, 2};
    if (studio.pasteClip(clip, 0, 0, index).isNotEmpty() || !studio.editAutomation(0, AutomationParameter::gain, 0, 0.5f)) return 928;
    const auto level = [](const Session& session) {
        const auto project = session.arrangement();
        Mixer mixer(rate, project.tracks.size());
        juce::AudioBuffer<float> output(2, 64);
        mixer.render(project, output.getArrayOfWritePointers(), 2, 64, 0);
        return output.getSample(0, 0);
    };
    if (!near(level(studio), 0.1)) return 929;
    clip.gain = 1;
    if (!studio.editClips({{index, clip}}, true) || !near(level(studio), 0.05)) return 930;
    auto mix = studio.arrangement().tracks.front().mix;
    mix.gain = juce::Decibels::decibelsToGain(6.0f);
    studio.setTrackMix(0, mix);
    if (!near(level(studio), 0.05 * mix.gain)) return 931;
    mix.gain = juce::Decibels::decibelsToGain(-6.0f);
    studio.setTrackMix(0, mix);
    const auto path = root.getChildFile("Gain trim").getChildFile("Project.udaw");
    auto reopened = std::make_unique<Session>();
    if (studio.saveProject(path).isNotEmpty() || reopened->openProject(path).isNotEmpty() ||
        !near(level(*reopened), 0.05 * mix.gain) ||
        reopened->arrangement().tracks.front().activeAutomation(AutomationParameter::gain) != Envelope{{0, 0.5f}})
        return 932;
    AutomationLaneSettings bypassed;
    bypassed.bypassed = true;
    if (!reopened->setAutomationLaneSettings(0, AutomationParameter::gain, bypassed) ||
        !near(level(*reopened), 0.1 * mix.gain) || !near(reopened->arrangement().tracks.front().mix.gain, mix.gain))
        return 933;
    auto legacy = juce::JSON::parse(path);
    auto* legacyRoot = legacy.getDynamicObject();
    if (!legacyRoot) return 934;
    legacyRoot->setProperty("version", 41);
    const auto legacyPath = path.getSiblingFile("Legacy gain.udaw");
    if (!legacyPath.replaceWithText(juce::JSON::toString(legacy)) || reopened->openProject(legacyPath).isNotEmpty() ||
        !near(level(*reopened), 0.05) || !near(reopened->arrangement().tracks.front().mix.gain, mix.gain))
        return 935;
    auto legacyMix = reopened->arrangement().tracks.front().mix;
    legacyMix.gain *= 0.5f;
    reopened->setTrackMix(0, legacyMix);
    return near(level(*reopened), 0.025) ? 0 : 936;
}

int exerciseJoinAudioClips()
{
    constexpr int frames = 4800;
    const auto ramp = [](float first, float last) {
        auto source = std::make_shared<AudioSource>();
        source->name = "Ramp";
        source->rate = rate;
        source->samples.setSize(1, frames);
        for (int sample = 0; sample < frames; ++sample)
            source->samples.setSample(0, sample, juce::jmap(static_cast<float>(sample) / (frames - 1), first, last));
        Session::buildPeaks(*source);
        return source;
    };
    const Clip rising {ramp(0.1f, 0.8f), 0.4, 0, frames / rate};
    const Clip falling {ramp(0.8f, 0.1f), 0.45, 0, frames / rate};
    const Clip end {ramp(0.35f, 0.35f), 0.8, 0, frames / rate};
    Session studio;
    studio.addTrack("Join audio");
    std::vector<int> indices;
    if (studio.pasteClips({rising, falling, end}, 0, rising.start, indices).isNotEmpty()) return 921;
    const auto original = studio.snapshot();
    const auto budget = studio.audioMemoryAvailable();
    Clip consolidated, joined;
    if (Session::renderConsolidation(original, rate, budget, consolidated).isNotEmpty() ||
        consolidated.source->samples.getNumChannels() != 1 || !near(consolidated.duration(), 0.5) ||
        consolidated.source->samples.getSample(0, 3600) < 1.2f || !near(consolidated.source->samples.getSample(0, 9600), 0))
        return 922;
    if (Session::renderConsolidation({original[2], original[1], original[0]}, rate, budget, joined,
                                     Session::ClipSequence::endToEnd).isNotEmpty()) return 923;
    const auto& audio = joined.source->samples;
    if (audio.getNumChannels() != 1 || audio.getNumSamples() != frames * 3 || !near(joined.start, 0.4) ||
        !near(audio.getSample(0, 0), 0.1) || !near(audio.getSample(0, frames - 1), 0.8) ||
        !near(audio.getSample(0, frames), 0.8) || !near(audio.getSample(0, frames * 2 - 1), 0.1) ||
        !near(audio.getSample(0, frames * 2), 0.35)) return 924;
    int result = -1;
    if (!studio.installConsolidation(indices, joined, studio.revision(), result) || result != 0 ||
        studio.snapshot().size() != 1 || !studio.undo() || studio.snapshot() != original) return 925;

    auto stereo = std::make_shared<AudioSource>();
    stereo->rate = rate;
    stereo->samples.setSize(2, frames);
    juce::FloatVectorOperations::fill(stereo->samples.getWritePointer(0), 0.5f, frames);
    juce::FloatVectorOperations::fill(stereo->samples.getWritePointer(1), 0.25f, frames);
    auto mixed = falling;
    mixed.source = stereo;
    if (Session::renderConsolidation({rising, mixed}, rate, budget, joined, Session::ClipSequence::endToEnd).isNotEmpty()) return 926;
    const auto& mixedAudio = joined.source->samples;
    return mixedAudio.getNumChannels() == 2 && near(mixedAudio.getSample(0, 0), mixedAudio.getSample(1, 0)) &&
        near(mixedAudio.getSample(0, frames), 0.5) && near(mixedAudio.getSample(1, frames), 0.25) ? 0 : 927;
}

int exerciseRecordingEdits(const juce::File& root)
{
    Session studio;
    if (studio.addTrack("Input") != 0 || studio.addTrack("Backing") != 1 || studio.addTrack("Keys", true) != 2)
        return 454;
    const auto tone = [](float level, double frequency) {
        auto source = std::make_shared<AudioSource>();
        source->name = "Tone";
        source->rate = rate;
        source->samples.setSize(1, static_cast<int>(rate));
        for (int i = 0; i < source->samples.getNumSamples(); ++i)
            source->samples.setSample(0, i, frequency <= 0 ? level :
                level * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * i * frequency / rate)));
        Session::buildPeaks(*source);
        return source;
    };
    const auto testTone = tone(0.2f, 427.0);
    Clip original {testTone, 0, 0, 1};
    original.name = "Named region";
    original.fadeIn = 0.05;
    auto reversed = original;
    auto transposed = original;
    auto corrected = original;
    auto detailed = original;
    const auto budget = studio.audioMemoryAvailable();
    auto key = TempoChange::inherited(1);
    key.overrides.key = {9, 1};
    key.overrides.transpose = 3;
    const std::array timingChanges {key};
    if (Session::renderReversedClip(reversed, budget).isNotEmpty() || reversed.source == original.source ||
        reversed.fadeIn != 0 || reversed.fadeOut != original.fadeIn ||
        reversed.source->samples.getSample(0, 5) != original.source->samples.getSample(0, 47994) ||
        Session::renderTransposedClip(transposed, 12, budget).isNotEmpty() || transposed.duration() != original.duration() ||
        Session::renderCorrectedClip(corrected, {120, {}, timingChanges}, 1.0, budget).isNotEmpty() ||
        Session::renderDetailedPitch(detailed, {120, {}, timingChanges}, {1, 0.5, 0.75}, budget).isNotEmpty())
        return 455;
    const auto energy = [](const Clip& clip, double frequency, int start = 6000, int end = 42000) {
        double cosine = 0, sine = 0;
        for (int i = start; i < end; ++i)
        {
            const auto sample = clip.source->samples.getSample(0, i);
            const auto phase = juce::MathConstants<double>::twoPi * i * frequency / rate;
            cosine += sample * std::cos(phase);
            sine += sample * std::sin(phase);
        }
        return std::hypot(cosine, sine);
    };
    if (energy(transposed, 854) < 100 || energy(transposed, 854) < 5 * energy(transposed, 427) ||
        energy(corrected, 440) < 100 || energy(corrected, 440) < 3 * energy(corrected, 427) ||
        energy(detailed, 440) < 100 || energy(detailed, 440) < 3 * energy(detailed, 427) || detailed.duration() != original.duration())
        return 456;
    auto phrase = original;
    phrase.in = 0.1;
    phrase.out = 0.9;
    phrase.start = 4;
    if (Session::renderDetailedPitch(phrase, {}, {0, 0, 0, 1200}, budget, TimeRange{4.25, 4.55}).isNotEmpty() ||
        phrase.in != 0.1 || phrase.out != 0.9 || !phrase.offlineFx || phrase.offlineFx->dry.source != original.source ||
        energy(phrase, 854, 19000, 30000) < 5 * energy(phrase, 427, 19000, 30000)) return 1227;
    const auto* dry = original.source->samples.getReadPointer(0);
    const auto* tuned = phrase.source->samples.getReadPointer(0);
    if (!std::equal(dry, dry + 16800, tuned) || !std::equal(dry + 31200, dry + 48000, tuned + 31200)) return 1228;
    {
        const std::array<std::optional<double>, 7> contour {60.0, 60.0, 60.0, 60.6, 60.0, 60.0, 64.0};
        const auto middle = studio::smoothedPitch(contour, 3, 2);
        if (!(middle > 60.0 && middle < 60.6) || studio::smoothedPitch(contour, 6, 5) != 64.0) return 620;
    }
    auto pulse = tone(0, 0);
    for (const auto hit : {12000, 24000, 36000})
        for (int i = 0; i < 200; ++i)
            pulse->samples.setSample(0, hit + i, 0.7f * (1.0f - i / 200.0f));
    Clip warped {pulse, 0, 0, 1};
    const auto transients = Session::detectTransients(warped);
    if (transients.size() != 3 || !near(transients[1], 0.5) ||
        Session::renderWarpedClip(warped, {{0.25, 0.25}, {0.5, 0.57}, {0.75, 0.75}}, budget).isNotEmpty() ||
        warped.duration() != 1 || warped.source == pulse ||
        warped.source->samples.getMagnitude(0, 25500, 4500) < 0.03f)
        return 457;
    int first = -1, second = -1, backing = -1;
    const auto constant = tone(0.15f, 0);
    if (studio.pasteClip(original, 0, 0, first).isNotEmpty() || studio.pasteClip(original, 0, 1, second).isNotEmpty() ||
        studio.pasteClip({constant, 0, 0, 1}, 1, 0, backing).isNotEmpty())
        return 458;
    auto edited = studio.snapshot();
    Clip consolidated;
    const auto revision = studio.revision();
    int joined = -1;
    if (Session::renderConsolidation({edited[static_cast<size_t>(first)], edited[static_cast<size_t>(second)]},
                                     rate, budget, consolidated).isNotEmpty() ||
        studio.installConsolidation({first, second}, consolidated, revision + 1, joined) ||
        !studio.installConsolidation({first, second}, consolidated, revision, joined) ||
        studio.snapshot()[static_cast<size_t>(joined)].duration() != 2 || !studio.undo() ||
        studio.snapshot() != edited)
        return 459;
    const auto tracks = studio.arrangement().tracks;
    InstrumentBounce merge;
    if (studio.prepareTrackMerge({tracks[0].id, tracks[1].id}, true, merge).isNotEmpty())
        return 460;
    merge.render();
    int target = -1;
    if (!merge.source || !near(merge.source->samples.getSample(0, 6000), 0.15 + testTone->samples.getSample(0, 6000)) ||
        studio.finishTrackMerge(merge, target).isNotEmpty() || target != 3 ||
        !studio.arrangement().tracks[0].mix.muted || !studio.arrangement().tracks[1].mix.muted ||
        !studio.undo() || studio.snapshot() != edited)
        return 461;
    const auto pat = std::make_shared<MidiPattern>();
    pat->beats = 2;
    pat->notes.push_back({0.25, 0.5, 60, 100, 1});
    MidiClip midi {juce::Uuid{}, tracks[2].id, "Verse", 0, 2, pat, false, 2};
    const MidiClip next {juce::Uuid{}, tracks[2].id, "Chorus", 2, 2, pat, false, 2};
    if (!studio.putMidiClip(midi) || !studio.putMidiClip(next) || !studio.joinNextMidiClip(midi.id) ||
        studio.arrangement().midiClips.front().pattern->notes.size() != 2 ||
        !studio.undo() || !studio.setFollowSectionTranspose(tracks[2].id, true) || !studio.setTempoChange(1, key))
        return 462;
    studio.setMarker({"First section", 0, 1});
    studio.setMarker({"Second section", 1, 2});
    if (studio.reorderSection(0, 1).isNotEmpty())
        return 463;
    const auto arranged = studio.arrangement();
    const auto shifted = std::find_if(arranged.midiClips.begin(), arranged.midiClips.end(),
                                    [&](const MidiClip& clip) { return clip.id == midi.id; });
    if (shifted == arranged.midiClips.end() || !near(shifted->beat, 2) || arranged.range != TimeRange{1, 2} ||
        transposedMidiKey(*shifted, arranged.tracks[2], arranged.timing(), 2.25, 60) != 65 ||
        !studio.undo() || studio.arrangement().clips != edited || !studio.redo())
        return 464;
    const auto file = root.getChildFile("Recording edits").getChildFile("Project.udaw");
    Session reopened;
    if (studio.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty())
        return 465;
    const auto restored = reopened.arrangement();
    if (!restored.tracks[2].followSectionTranspose || restored.tempoChanges.front().overrides.transpose != 3 ||
        restored.midiClips.front().transpose != 2 || restored.clips.front().name != "Named region")
        return 466;
    return 0;
}

int exercisePluginParameterHistory(const juce::File& root)
{
    const auto amp = [](int preset) {
        auto patch = studio::builtInGuitarPatch(studio::guitarPatchPresetBase + preset, false);
        const auto found = std::find_if(patch.plugins.begin(), patch.plugins.end(), [](const PluginSlot& slot) { return slot.name == "Amp Head"; });
        return found == patch.plugins.end() ? PluginSlot{} : *found;
    };
    auto plugIn = amp(0);
    auto changed = amp(2);
    juce::String error;
    plugIn.live = PluginRuntime::load(plugIn, rate, false, error);
    if (!plugIn.live || !changed.savedState) return 1511;
    Session session;
    if (session.addTrack() != 0) return 1511;
    auto track = session.arrangement().tracks.front();
    track.plugins.push_back(plugIn);
    if (!session.setTrackSettings(0, track)) return 1511;
    session.renameTrack(0, "Guitar");
    const auto opening = session.arrangement().tracks.front();
    const auto before = std::make_shared<const juce::MemoryBlock>(plugIn.live->captureState());
    plugIn.live->restorePreviewState(*changed.savedState, plugIn.live->changes() + 1);
    const auto after = plugIn.live->captureState();
    const auto revision = session.revision();
    const std::array edits {PluginHistoryEdit{plugIn.live, before}};
    if (*before == after || !session.keepChannelSettingsPreview(0, opening, edits) ||
        session.revision() == revision) return 1512;
    const auto hasState = [](Session& target, const juce::MemoryBlock& expected) {
        const auto project = target.arrangement();
        const auto& slots = project.tracks.front().plugins;
        return slots.size() == 1 && slots.front().live && slots.front().live->captureState() == expected;
    };
    const auto file = root.getChildFile("Plugin history").getChildFile("Project.udaw");
    auto snapshot = session.prepareProjectSave(ProjectSaveMode::regular);
    if (Session::savePreparedProject(snapshot, file, true, {}, nullptr, ProjectSaveMode::regular, {}).isNotEmpty())
        return 1514;
    PreparedProject decoded;
    if (Session::prepareProject(file, decoded).isNotEmpty() || decoded.undo.empty()) return 1516;
    const auto& previous = decoded.undo.back().tracks.front().plugins;
    const auto& latest = decoded.arrangement.tracks.front().plugins;
    if (previous.size() != 1 || !previous.front().reloadInHistory || !previous.front().savedState ||
        *previous.front().savedState != *before || latest.size() != 1 || !latest.front().reloadInHistory) return 1516;
    if (!session.undo() || !hasState(session, *before) || !session.undo() || !hasState(session, *before) ||
        !session.redo() || !hasState(session, *before) || !session.redo() || !hasState(session, after)) return 1513;
    Session reopened;
    if (reopened.openProject(file).isNotEmpty() || !hasState(reopened, after) ||
        !reopened.undo() || !hasState(reopened, *before) || !reopened.redo() || !hasState(reopened, after)) return 1514;
    return 0;
}

int exerciseAutoScore(const juce::File& root)
{
    auto session = std::make_unique<Session>();
    auto& studio = *session;
    constexpr auto duration = 0.35;
    const auto tone = [](double hz, int channel, double level) {
        auto source = std::make_shared<AudioSource>();
        source->name = "Score test";
        source->rate = rate;
        source->samples.setSize(2, juce::roundToInt(duration * rate));
        source->samples.clear();
        for (int frame = 0; frame < source->samples.getNumSamples(); ++frame)
        {
            const auto signal = level * std::sin(juce::MathConstants<double>::twoPi * hz * frame / rate);
            source->samples.setSample(channel, frame, static_cast<float>(signal));
        }
        Session::buildPeaks(*source);
        return source;
    };
    int added = -1;
    if (studio.pasteClip({tone(110, 0, 0.32), 0, 0, duration}, 0, 0.5, added).isNotEmpty() ||
        studio.pasteClip({tone(164.8138, 1, 0.19), 0, 0, duration}, 0, 0.90, added).isNotEmpty() ||
        studio.pasteClip({tone(220, 1, 0.30), 0, 0, duration, 1, true}, 0, 1.9, added).isNotEmpty()) return 1996;
    const auto project = studio.arrangement();
    const auto id = project.tracks.front().id;
    std::atomic<bool> cancel {false};
    auto notes = std::make_shared<studio::AutoScore>();
    const auto error = studio::transcribeAutoScore(project, 0, *notes, cancel);
    if (!studio::hasAudioForAutoScore(project, 0) || error.isNotEmpty() || notes->size() != 2 ||
        (*notes)[0].pitch != 45 || (*notes)[1].pitch != 52 ||
        !near((*notes)[0].start, 0.5, 0.04) || !near((*notes)[1].start, 0.90, 0.04))
    {
        std::cerr << "Auto score: " << error << ", detected " << notes->size() << " notes.\n";
        for (const auto& note : *notes) std::cerr << note.pitch << " at " << note.start << " s\n";
        return 1996;
    }
    {
        auto spaced = project;
        spaced.clips[1].start = 1.4;
        auto alternate = spaced.clips.front();
        alternate.lane = 1;
        alternate.start = 2.5;
        spaced.clips.push_back(alternate);
        std::vector<studio::MidiPhrase> phrases;
        const auto failure = studio::transcribeTrackToMidi(spaced, 0, {}, phrases);
        if (failure.isNotEmpty() || phrases.size() != 2 ||
            phrases[0].pattern.notes.size() != 1 || phrases[1].pattern.notes.size() != 1 ||
            phrases[0].pattern.notes[0].key != 45 || phrases[1].pattern.notes[0].key != 52 ||
            !near(spaced.timing().midiTimeAtQuarter(phrases[0].start), 0.5, 0.001) ||
            !near(spaced.timing().midiTimeAtQuarter(phrases[1].start), 1.4, 0.001))
        {
            std::cerr << "Track to MIDI: timing or active lane failed: " << failure << "\n";
            return 1998;
        }
        Arrangement converted;
        auto& track = converted.tracks.emplace_back();
        track.isMidi = true;
        track.name = "Transcription";
        for (const auto& phrase : phrases)
            converted.midiClips.push_back({juce::Uuid{}, track.id, track.name, phrase.start, phrase.pattern.beats,
                                           std::make_shared<MidiPattern>(phrase.pattern)});
        std::vector<juce::Uuid> targets;
        auto destination = std::make_unique<Session>();
        const auto path = root.getChildFile("Track to MIDI").getChildFile("Project.udaw");
        auto restored = std::make_unique<Session>();
        if (destination->pasteTracks(std::move(converted), {}, targets).isNotEmpty() || targets.size() != 1 ||
            destination->saveProject(path).isNotEmpty() || restored->openProject(path).isNotEmpty()) return 1998;
        const auto savedMidi = restored->arrangement().midiClips;
        if (savedMidi.size() != phrases.size()) return 1998;
        for (size_t i = 0; i < phrases.size(); ++i)
            if (savedMidi[i].track != targets.front() || !near(savedMidi[i].beat, phrases[i].start, .001) ||
                !savedMidi[i].pattern || savedMidi[i].pattern->notes.size() != 1 ||
                savedMidi[i].pattern->notes.front().key != phrases[i].pattern.notes.front().key) return 1998;

        for (auto& clip : spaced.clips) clip.muted = true;
        if (studio::transcribeTrackToMidi(spaced, 0, {}, phrases).isEmpty() ||
            studio::transcribeTrackToMidi(project, 0, {-12, .06, false}, phrases).isEmpty()) return 1998;
    }
    if (!studio.setAutoScore(id, notes, project.revision) || !studio.setAutoScoreVisible(id, false) ||
        studio.arrangement().clips.size() != project.clips.size()) return 1997;
    const auto file = root.getChildFile("Auto score").getChildFile("Project.udaw");
    auto reopened = std::make_unique<Session>();
    if (studio.saveProject(file).isNotEmpty() || reopened->openProject(file).isNotEmpty()) return 1997;
    const auto saved = reopened->arrangement().tracks.front();
    if (!saved.autoScore || saved.autoScoreVisible || *saved.autoScore != *notes ||
        !reopened->setAutoScore(id, {}, reopened->revision()) || !reopened->undo() ||
        !reopened->arrangement().tracks.front().autoScore) return 1997;
    return 0;
}

int exerciseRecordingTools()
{
    constexpr auto radians = juce::MathConstants<double>::twoPi;
    auto source = std::make_shared<AudioSource>();
    source->rate = rate;
    source->samples.setSize(1, 72000);
    for (int i = 0; i < source->samples.getNumSamples(); ++i)
    {
        const auto t = i / rate;
        const auto pitch = t > 0.12 && t < 0.42 ? 110.0 : t > 0.55 && t < 0.88 ? 146.832 : 0.0;
        source->samples.setSample(0, i, static_cast<float>(0.21 * std::sin(radians * pitch * t)));
    }
    Clip clip;
    clip.source = source;
    clip.out = 1.15;
    clip.start = 2;
    MidiPattern result;
    if (studio::transcribeAudio(clip, {120, {}, {}}, {}, result).isNotEmpty() ||
        result.notes.size() != 2 || result.notes[0].key != 45 || result.notes[1].key != 50 ||
        !near(result.notes[0].beat, 0.24, 0.08) || !near(result.notes[1].beat, 1.10, 0.08) ||
        !near(result.beats, 2.30, 1e-6)) return 1540;

    auto swungClip = clip;
    swungClip.start = 2.1875;
    std::array sections {TempoChange::inherited(1)};
    sections.front().overrides.swing = 75;
    const TempoMap swungMap {120, {}, sections};
    const auto origin = swungMap.midiQuarterAtTime(swungClip.start);
    const auto seconds = [&](double beat) { return swungMap.midiTimeAtQuarter(origin + beat) - swungClip.start; };
    MidiPattern swung;
    if (studio::transcribeAudio(swungClip, swungMap, {}, swung).isNotEmpty() ||
        swung.notes.size() != result.notes.size() || !near(seconds(swung.beats), swungClip.duration())) return 1412;
    for (size_t i = 0; i < result.notes.size(); ++i)
        if (!near(seconds(swung.notes[i].beat), result.notes[i].beat / 2) ||
            !near(seconds(swung.notes[i].beat + swung.notes[i].length),
                  (result.notes[i].beat + result.notes[i].length) / 2)) return 1412;

    MidiPattern quiet;
    {
        auto chordSource = std::make_shared<AudioSource>();
        chordSource->rate = rate;
        chordSource->samples.setSize(2, static_cast<int>(rate));
        const std::array keys {60, 64, 67};
        for (int i = 0; i < chordSource->samples.getNumSamples(); ++i)
        {
            float value = 0;
            for (const auto key : keys)
                value += 0.15f * std::sin(2.0 * std::numbers::pi * 440 * std::exp2((key - 69) / 12.0) * i / rate);
            chordSource->samples.setSample(0, i, value);
            chordSource->samples.setSample(1, i, -value);
        }
        const auto openDiskSource = [](const juce::File& file, const AudioSource& input) -> std::shared_ptr<AudioSource> {
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
                auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(input.rate)
                    .withNumChannels(input.channels()).withBitsPerSample(24));
                if (!writer || !writer->writeFromAudioSampleBuffer(input.samples, 0, input.frameCount()))
                    return {};
            }
            auto audio = std::make_shared<AudioSource>();
            audio->rate = input.rate;
            audio->disk = DiskRecording::open(file);
            return audio->disk ? audio : nullptr;
        };
        const juce::TemporaryFile chordFile(".wav"), melodyFile(".wav");
        const auto diskChord = openDiskSource(chordFile.getFile(), *chordSource);
        const auto diskMelody = openDiskSource(melodyFile.getFile(), *source);
        if (!diskChord || !diskMelody) return 1545;
        for (const auto& audio : {chordSource, diskChord})
        {
            MidiPattern chord;
            if (studio::transcribeAudio({audio, 0, 0, 1}, {120, {}, {}}, {-35, 0.2, true}, chord).isNotEmpty() ||
                chord.notes.size() != keys.size()) return 1545;
            for (size_t i = 0; i < keys.size(); ++i)
                if (chord.notes[i].key != keys[i] || chord.notes[i].beat > 0.1 || chord.notes[i].length < 1.8)
                    return 1545;
        }
        Arrangement poly;
        poly.tracks.emplace_back();
        poly.clips.push_back({chordSource, 0, 0, 1});
        poly.clips.back().start = 2.0;
        poly.clips.push_back(poly.clips.front());
        std::vector<studio::MidiPhrase> phrases;
        if (studio::transcribeTrackToMidi(poly, 0, {-35, .2, true}, phrases).isNotEmpty() ||
            phrases.size() != 1 || phrases[0].pattern.notes.size() != keys.size()) return 1545;
        for (size_t i = 0; i < keys.size(); ++i)
            if (phrases[0].pattern.notes[i].key != keys[i]) return 1545;
        auto diskClip = clip;
        diskClip.source = diskMelody;
        MidiPattern melody;
        if (studio::transcribeAudio(diskClip, {120, {}, {}}, {}, melody).isNotEmpty() ||
            melody.notes.size() != 2 || melody.notes[0].key != 45 || melody.notes[1].key != 50)
            return 1546;
    }
    source->samples.applyGain(0.003f);
    if (studio::transcribeAudio(clip, {120, {}, {}}, {-60, 0.06}, quiet).isEmpty() ||
        studio::transcribeAudio(clip, {120, {}, {}}, {-75, 0.06}, quiet).isNotEmpty() ||
        quiet.notes.size() != 2 || quiet.notes[0].key != 45 || quiet.notes[1].key != 50)
        return 1544;

    uint32_t random = 71;
    for (int i = 0; i < source->samples.getNumSamples(); ++i)
    {
        random = random * 1664525u + 1013904223u;
        const auto t = i / rate;
        const auto hiss = 0.032 * (static_cast<double>(random >> 8) / 8388608 - 1);
        const auto note = t >= 0.45 && t < 1.04 ? 0.21 * std::sin(radians * 330 * t) : 0.0;
        source->samples.setSample(0, i, static_cast<float>(hiss + 0.039 * std::sin(radians * 60 * t) + note));
    }
    const auto before = clip.source;
    const auto error = studio::cleanRecording(clip, {0.05, 0.30, 18, 60, true}, 16 * 1024 * 1024);
    const auto dry = before->samples.getRMSLevel(0, 14400, 4800);
    if (error.isNotEmpty() || clip.source == before || !clip.offlineFx || clip.offlineFx->dry.source != before ||
        clip.source->samples.getRMSLevel(0, 14400, 4800) >= 0.56f * dry ||
        clip.source->samples.getRMSLevel(0, 28800, 8192) < 0.10f ||
        clip.source->samples.getSample(0, 70000) != before->samples.getSample(0, 70000))
    {
        std::cerr << "Cleanup render check failed. " << error << '\n';
        return 1541;
    }

    auto imported = std::make_shared<AudioSource>(*source);
    imported->rate = 44100;
    Clip selected {imported, 0, 0.05, 1.05};
    Session previewSession;
    const auto playbackRate = previewSession.sampleRate();
    constexpr auto previewBudget = 16 * 1024 * 1024;
    std::shared_ptr<const AudioSource> dryPreview, wetPreview;
    if (studio::previewRecordingCleanup(selected, {0, 0, 0, 0, false}, playbackRate, previewBudget, dryPreview).isNotEmpty() ||
        studio::previewRecordingCleanup(selected, {0, 0.30, 18, 60, true}, playbackRate, previewBudget, wetPreview).isNotEmpty() ||
        dryPreview->samples.getNumSamples() != playbackRate || wetPreview->samples.getNumSamples() != playbackRate ||
        dryPreview->samples.getSample(0, 100) != dryPreview->samples.getSample(1, 100) ||
        wetPreview->samples.getRMSLevel(0, 13000, 4000) >= dryPreview->samples.getRMSLevel(0, 13000, 4000) ||
        !previewSession.previewAudio(dryPreview) || !previewSession.previewAudio(wetPreview))
        return 1542;

    const auto spectrum = studio::previewSpectralRepair(selected, {0.1, 0.3}, {50, 75, 18}, previewBudget, true, playbackRate);
    if (!spectrum || spectrum->samples.getNumSamples() != std::llround(0.2 * playbackRate) ||
        !previewSession.previewAudio(spectrum))
        return 1543;
    return 0;
}

int exerciseStudioTrackPatches(const juce::File& root)
{
    const auto catalog = studio::scanTrackPatches(root.getChildFile("Studio patch fixtures"));
    auto source = std::make_shared<AudioSource>();
    source->rate = rate;
    source->samples.setSize(1, static_cast<int>(rate * 0.25));
    for (int i = 0; i < source->samples.getNumSamples(); ++i)
    {
        const auto phase = juce::MathConstants<double>::twoPi * i / rate;
        source->samples.setSample(0, i, static_cast<float>(
            0.2 * std::sin(phase * 220) + 0.08 * std::sin(phase * 1100) + 0.02 * std::sin(phase * 3800)));
    }
    const Clip clip{source, 0, 0, source->duration()};
    std::set<int> ids;
    const auto session = std::make_unique<Session>();
    if (session->addTrack({}, true) != 0) return 1550;
    const auto midiId = session->arrangement().tracks[0].id;
    const auto instrument = studio::buildFactoryTrackPatch(0);
    if (!session->applyTrackPatch(midiId, instrument, session->revision())) return 1550;
    int utilities = 0;
    int voices = 0;
    int vocalFx = 0;
    for (const auto& entry : catalog)
    {
        if (entry.preset < studio::studioTrackPatchBase) continue;
        const auto fail = [&] {
            std::fprintf(stderr, "Studio track patch failed verification: %s\n", entry.name.toRawUTF8());
            return 1551;
        };
        auto patch = studio::buildFactoryTrackPatch(entry.preset);
        const bool utility = entry.type == studio::TrackPatchType::mixAndFx;
        const bool voice = entry.type == studio::TrackPatchType::midi || entry.type == studio::TrackPatchType::synth;
        if (!entry.builtIn() || !ids.insert(entry.preset).second || entry.description.isEmpty() ||
            patch.name != entry.name || patch.isMidi != voice || patch.instrument.has_value() != voice ||
            entry.supports(false) != !voice || entry.supports(true) != (voice || utility)) return fail();
        const bool vocal = entry.preset >= studio::studioVocalPatchBase;
        const auto vocalRecipe = vocal && !patch.plugins.empty() ? patch.plugins.back().savedState : nullptr;
        PluginRuntime::loadStockInserts(patch, rate, true);
        if (!voice && patch.plugins.empty()) return fail();
        for (const auto& insert : patch.plugins)
            if (!insert.live || !insert.savedState || insert.savedState->isEmpty()) return fail();
        if (vocal)
        {
            ++vocalFx;
            if (!vocalRecipe || entry.group != "Vocal FX" || patch.plugins.back().live->description().pluginFormatName != "VST3")
                return fail();
            const auto& state = *patch.plugins.back().savedState;
            const auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
            const auto* component = xml ? xml->getChildByName("IComponent") : nullptr;
            juce::MemoryBlock payload;
            if (!component || !payload.fromBase64Encoding(component->getAllSubText()) ||
                payload.getSize() < vocalRecipe->getSize() ||
                std::memcmp(payload.getData(), vocalRecipe->getData(), vocalRecipe->getSize()) != 0) return fail();
        }
        if (utility)
        {
            ++utilities;
            if (!session->applyTrackPatch(midiId, patch, session->revision(), TrackPatchScope::mixAndFx) ||
                session->arrangement().tracks[0].synth != instrument.synth) return fail();
        }
        if (voice)
        {
            ++voices;
            juce::String error;
            patch.instrument->live = PluginRuntime::load(*patch.instrument, rate, true, error, true);
            if (!patch.instrument->live) return fail();
        }
        const auto rendered = Session::renderSoundPreview(std::move(patch), voice ? std::nullopt : std::optional{clip},
                                                          rate, 120, {}, !voice);
        if (!rendered || rendered->samples.getNumSamples() == 0) return fail();
        for (int channel = 0; channel < rendered->samples.getNumChannels(); ++channel)
        {
            const auto* samples = rendered->samples.getReadPointer(channel);
            const auto frames = rendered->samples.getNumSamples();
            if (!std::all_of(samples, samples + frames, [](auto value) { return std::isfinite(value); }) ||
                rendered->samples.getMagnitude(channel, 0, frames) < 0.00001f) return fail();
        }
    }
    return ids.size() == 146 && vocalFx == 20 && utilities == 17 && voices == 25 ? 0 : 1552;
}

int exerciseGuitarPatches(const juce::File& root)
{
    const auto folder = root.getChildFile("Guitar patches");
    auto catalog = studio::scanTrackPatches(folder);
    for (const auto& entry : catalog)
        if (entry.builtIn() && studio::buildFactoryTrackPatch(entry.preset).guitarRig)
            return 1515;
    std::erase_if(catalog, [](const auto& item) {
        const auto index = item.preset - studio::guitarPatchPresetBase;
        return index < 0 || index >= static_cast<int>(studio::guitarPatches.size());
    });
    if (catalog.size() != studio::guitarPatches.size()) return 1500;
    juce::Array<juce::PluginDescription> available;
    for (const auto* product : {PluginRuntime::soundMeadowName, "uDAW Sound Meadow Amp Studio", "uDAW Cabinet IR Loader"})
    {
        auto entry = PluginRuntime::installedUdawPlugin(product);
        if (!entry) return 1500;
        available.add(*entry);
    }
    const auto all = studio::scanTrackPatches(folder, {}, &available);
    for (const auto& item : catalog)
        if (std::none_of(all.begin(), all.end(), [&](const auto& visible) { return visible.preset == item.preset; }))
            return 1500;
    available.remove(0);
    const auto withoutBoard = studio::scanTrackPatches(folder, {}, &available);
    const auto bassDi = studio::guitarPatchPresetBase + studio::firstBassDiPatch;
    const auto studioAmp = studio::guitarPatchPresetBase + studio::firstAmpStudioGuitarPatch;
    if (std::any_of(withoutBoard.begin(), withoutBoard.end(), [&](const auto& item) { return item.preset == bassDi; }) ||
        std::none_of(withoutBoard.begin(), withoutBoard.end(), [&](const auto& item) { return item.preset == studioAmp; }))
        return 1500;
    const auto phrase = studio::guitarPatchAuditionPhrase(rate);
    float comboLevel = 0, radioLevel = 0;
    std::shared_ptr<const AudioSource> previous;
    for (const auto& item : catalog)
    {
        auto patch = studio::builtInGuitarPatch(item.preset, true);
        const auto index = item.preset - studio::guitarPatchPresetBase;
        if (!item.builtIn() || patch.name != item.name || patch.plugins.empty()) return 1501;
        if (index >= studio::firstBassDiPatch && index < studio::midnightTwangPatch)
        {
            if (patch.badge != TrackBadge::bassGuitar || patch.plugins.size() != 1 ||
                !patch.plugins.front().description.contains("udaw.ivory-coast")) return 1501;
        }
        else if (index >= studio::firstAmpStudioGuitarPatch && index < studio::firstBassDiPatch)
        {
            if (patch.plugins.size() != 1 || !patch.plugins.front().description.contains("udaw.sound-meadow-amp-studio")) return 1501;
        }
        else if (index < studio::firstSongGuitarPatch && patch.plugins.size() < 2) return 1501;
        if (index >= studio::firstSongGuitarPatch)
        {
            const auto bass = studio::guitarPatches[static_cast<size_t>(index)].bass;
            if (item.group != studio::tr(bass ? "Bass" : "Guitar") || !item.supports(false) ||
                patch.badge != (bass ? TrackBadge::bassGuitar : TrackBadge::electricGuitar)) return 1501;
        }
        if (index == studio::midnightTwangPatch &&
            (item.group != studio::tr("Guitar") || patch.plugins.size() != 3 ||
             !patch.plugins[0].description.contains("udaw.amp-collection") ||
             !patch.plugins[1].description.contains("udaw.cabinet-ir") ||
             !patch.plugins[2].description.contains("udaw.ivory-coast")))
        {
            std::fprintf(stderr, "Midnight Twang found in group %s with %zu inserts.\n", item.group.toRawUTF8(), patch.plugins.size());
            for (const auto& slot : patch.plugins) std::fprintf(stderr, "  %s\n", slot.description.toRawUTF8());
            return 1501;
        }
        PluginRuntime::loadStockInserts(patch, rate, true);
        for (const auto& slot : patch.plugins)
            if (!slot.live || !slot.savedState || slot.savedState->isEmpty())
            {
                std::fprintf(stderr, "Guitar patch %s could not load %s.\n", item.name.toRawUTF8(), slot.name.toRawUTF8());
                return 1501;
            }
        const auto audio = Session::renderSoundPreview(std::move(patch), phrase, rate, 120, {}, true);
        const auto frames = juce::roundToInt(rate * (phrase.duration() + 0.34));
        const bool distantRadio = item.name == studio::tr("Radio Across the Room");
        const auto level = audio ? audio->samples.getRMSLevel(0, 0, audio->samples.getNumSamples()) : 0.0f;
        if (!audio || audio->samples.getNumSamples() != frames || level < (distantRadio ? 0.001f : 0.008f) ||
            audio->samples.getMagnitude(0, frames - 25, 25) > 0.015f)
        {
            std::fprintf(stderr, "Guitar patch failed its render check: %s\n", item.name.toRawUTF8());
            return 1502;
        }
        if (previous)
        {
            const auto* current = audio->samples.getReadPointer(0);
            const auto* earlier = previous->samples.getReadPointer(0);
            double difference = 0;
            for (int i = 0; i < frames; ++i) difference += std::abs(current[i] - earlier[i]);
            if (!std::isfinite(difference) || difference / frames < 0.002)
            {
                std::fprintf(stderr, "Guitar auditions too similar: %s and %s.\n", item.name.toRawUTF8(), previous->name.toRawUTF8());
                return 1503;
            }
        }
        if (item.name == studio::tr("Pocket Combo")) comboLevel = level;
        if (distantRadio) radioLevel = level;
        previous = audio;
    }
    if (radioLevel <= 0 || radioLevel >= comboLevel * 0.75f)
    {
        std::fprintf(stderr, "Expected the radio patch to be quieter than the combo (radio %.5f, combo %.5f).\n",
                     radioLevel, comboLevel);
        return 1516;
    }

    const auto session = std::make_unique<Session>();
    if (session->addTrack() != 0) return 1504;
    const auto id = session->arrangement().tracks.front().id;
    auto patch = studio::builtInGuitarPatch(catalog.front().preset, false);
    PluginRuntime::loadStockInserts(patch, rate, true);
    if (!session->applyTrackPatch(id, patch, session->revision()) || !session->undo() ||
        !session->arrangement().tracks.front().plugins.empty() || !session->redo()) return 1504;
    const auto file = folder.getChildFile("My Jazz.udawpatch");
    Track recalled;
    if (session->saveTrackPatch(id, file, "My Jazz").isNotEmpty() ||
        Session::readTrackPatch(file, recalled, session->audioMemoryAvailable()).isNotEmpty() || recalled.name != "My Jazz" ||
        recalled.plugins.size() != patch.plugins.size()) return 1505;
    for (size_t i = 0; i < patch.plugins.size(); ++i)
        if (!recalled.plugins[i].savedState || *recalled.plugins[i].savedState != *patch.plugins[i].savedState) return 1505;
    const auto unified = studio::scanTrackPatches(folder);
    if (std::none_of(unified.begin(), unified.end(), [&](const auto& item) {
            return item.file == file && item.group == "Ungrouped" && item.type == studio::TrackPatchType::audio;
        })) return 1505;

    if (session->addTrack({}, true) != 1) return 1506;
    const auto midiId = session->arrangement().tracks[1].id;
    const auto synth = studio::buildFactoryTrackPatch(0);
    if (!session->applyTrackPatch(midiId, synth, session->revision())) return 1506;
    const auto opening = session->arrangement().tracks[1];
    const auto mixFile = folder.getChildFile("Guitar").getChildFile("Jazz chain.udawpatch");
    if (session->saveTrackPatch(id, mixFile, "Jazz chain", TrackPatchScope::mixAndFx).isNotEmpty()) return 1507;
    TrackPatchScope scope {};
    if (Session::readTrackPatch(mixFile, recalled, session->audioMemoryAvailable(), &scope).isNotEmpty() ||
        scope != TrackPatchScope::mixAndFx || recalled.plugins.size() != patch.plugins.size()) return 1507;
    const auto grouped = studio::scanTrackPatches(folder);
    if (std::none_of(grouped.begin(), grouped.end(), [&](const auto& item) {
            return item.file == mixFile && item.group == "Guitar" && item.type == studio::TrackPatchType::mixAndFx &&
                   item.supports(false) && item.supports(true);
        })) return 1507;
    for (auto& slot : recalled.plugins)
    {
        juce::String error;
        slot.live = PluginRuntime::load(slot, rate, false, error);
        if (!slot.live) return 1505;
    }
    const auto revision = session->revision();
    if (session->applyTrackPatch(midiId, patch, revision) ||
        !session->applyTrackPatch(midiId, studio::buildFactoryTrackPatch(7), revision, TrackPatchScope::full, true, &opening) ||
        !session->applyTrackPatch(midiId, recalled, revision, scope, true, &opening) ||
        session->revision() != revision) return 1508;
    const auto preview = session->arrangement().tracks[1];
    if (preview.drumKit || preview.synth != opening.synth || preview.plugins.size() != patch.plugins.size() ||
        std::any_of(preview.plugins.begin(), preview.plugins.end(), [](const auto& slot) { return !slot.live; }) ||
        !session->setTrackSettings(1, opening, true) || !session->arrangement().tracks[1].plugins.empty() ||
        session->revision() != revision) return 1508;
    if (!session->applyTrackPatch(midiId, recalled, revision, scope, true, &opening) ||
        !session->keepChannelSettingsPreview(1, opening) || session->revision() == revision ||
        !session->undo() || !session->arrangement().tracks[1].plugins.empty() || !session->redo() ||
        session->arrangement().tracks[1].plugins.size() != patch.plugins.size()) return 1509;

    auto pulse = std::make_shared<AudioSource>();
    pulse->rate = session->sampleRate();
    pulse->samples.setSize(2, 125);
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < 125; ++i) pulse->samples.setSample(side, i, 0.01f * (i % 17));
    juce::AudioBuffer<float> output(2, 512);
    if (!session->previewAudio(pulse, false, true)) return 1506;
    tick(*session, output, 512);
    for (int i = 0; i < 512; ++i)
        if (!near(output.getSample(0, i), 0.65f * pulse->samples.getSample(0, i % 125))) return 1506;
    if (!session->isPreviewingAudio()) return 1506;
    session->previewAudio({});
    return session->isPreviewingAudio() ? 1506 : 0;
}

int exerciseSoundDesign(const juce::File& root)
{
    const auto folder = root.getChildFile("Instruments and sounds");
    if (!folder.createDirectory().wasOk()) return 467;
    const auto session = std::make_unique<Session>();
    auto& studio = *session;
    if (studio.addTrack() != 0 || studio.addTrack({}, true) != 1 || studio.addTrack({}, true, false, true) != 2)
        return 467;
    const auto tracks = studio.arrangement().tracks;
    const auto file = folder.getChildFile("Guitar [118bpm] [Am].wav");
    juce::WavAudioFormat wav;
    if (!createFixture(file, wav)) return 468;
    SampleInstrument instrument;
    if (Session::readSampleInstrument(file, studio.audioMemoryAvailable(), instrument).isNotEmpty()) return 468;
    instrument.in = 0.1;
    instrument.out = 0.85;
    instrument.root = 53;
    instrument.slices = 4;
    if (!studio.setSampleInstrument(tracks[1].id, instrument, studio.revision())) return 469;
    const auto sampler = studio.arrangement().tracks[1];
    const auto samplePreview = Session::renderSoundPreview(sampler, {}, rate, 120);
    if (!samplePreview || samplePreview->samples.getMagnitude(0, 0, samplePreview->samples.getNumSamples()) < 0.2f ||
        studio.arrangement().tracks[1].badge != TrackBadge::sample)
        return 470;
    const auto rig = GuitarRig::preset(2);
    if (!studio.setGuitarRig(tracks[0].id, rig, studio.revision())) return 471;
    const auto processed = Session::renderSoundPreview(studio.arrangement().tracks[0], {}, rate, 120);
    const auto dry = Session::renderSoundPreview(tracks[0], {}, rate, 120);
    if (!processed || !dry || near(processed->samples.getRMSLevel(0, 1000, 6000), dry->samples.getRMSLevel(0, 1000, 6000), 0.01))
        return 472;
    PatchMacros macros;
    macros.morph(1, 0);
    if (macros.values != macros.corners[1] || !studio.setPatchMacros(tracks[0].id, macros, studio.revision(), true))
        return 473;
    macros.morph(1, 1);
    if (!studio.setPatchMacros(tracks[0].id, macros, studio.revision(), false) ||
        !studio.undo() || studio.arrangement().tracks[0].patchMacros || !studio.redo())
        return 474;
    DrumSteps design;
    design.rows[0][0] = {112, 3, 63};
    design.rows[1][8] = {96, 1, 100};
    auto steps = patternFromSteps(design);
    if (!steps.valid() || steps.notes.size() != 4 || steps.notes.front().chance != 63 ||
        steps.notes[0].chanceGroup != steps.notes[1].chanceGroup)
        return 475;
    int successful = 0;
    for (int repeat = 0; repeat < 50; ++repeat)
    {
        const auto plays = playsMidiNote(steps.notes[0], repeat);
        if (plays != playsMidiNote(steps.notes[1], repeat)) return 475;
        successful += plays;
    }
    if (successful == 0 || successful == 50) return 475;
    juce::Uuid stepId;
    if (!studio.placeLoopPattern("Drum steps", std::move(steps), 0, tracks[2].id, true, studio.revision(), stepId, design))
        return 476;
    std::atomic<bool> cancelled {false};
    DrummerOptions options;
    options.firstBar = 3;
    options.bars = 1;
    options.followMix = false;
    auto generated = Drummer::generate(studio.arrangement(), rate, tracks[2].id, options, cancelled);
    if (generated.size() != 1 || !generated.front().drummer ||
        studio.installDrumPatterns(tracks[2].id, options, generated, studio.revision()).isNotEmpty())
        return 477;
    auto designEdit = generated.front();
    designEdit.drummer->kit = 1;
    designEdit.drummer->intensity = 65;
    designEdit.pattern = std::make_shared<MidiPattern>(Drummer::renderRegion(*designEdit.drummer));
    if (designEdit.pattern->notes.empty() || std::any_of(designEdit.pattern->notes.begin(), designEdit.pattern->notes.end(),
        [](const MidiNote& midi) { return drumRow(midi.key) != 0; }) || !studio.putMidiClip(designEdit))
        return 478;
    const auto patchDir = folder.getChildFile("Patches");
    const auto patchFile = patchDir.getChildFile("Slice Kit.udawpatch");
    Track patch;
    if (studio.saveTrackPatch(tracks[1].id, patchFile, "Slice Kit").isNotEmpty() ||
        Session::readTrackPatch(patchFile, patch, studio.audioMemoryAvailable()).isNotEmpty() ||
        !patch.sampleInstrument || patch.sampleInstrument->root != instrument.root || patch.sampleInstrument->slices != 4 ||
        !studio.applyTrackPatch(tracks[1].id, patch, studio.revision()) ||
        studio.arrangement().tracks[1].sampleInstrument->source != instrument.source)
        return 479;
    const auto patches = studio::scanTrackPatches(patchDir);
    const auto catalog = studio::scanLoopLibrary({folder.getFullPathName()});
    for (int style = 0; style < RhythmStyles::count; ++style)
    {
        int tempo = 0, kinds = 0;
        for (const auto& loop : catalog)
            if (loop.preset == style)
            {
                if (loop.bpm < 30 || loop.bpm > 300 || (tempo && tempo != loop.bpm)) return 480;
                tempo = loop.bpm;
                kinds |= loop.kind == studio::LibrarySound::Kind::audio ? 1 : 2;
            }
        if (kinds != 3) return 480;
    }
    if (std::none_of(patches.begin(), patches.end(), [](const studio::TrackPatchEntry& item) {
            return item.name == "Slice Kit" && item.type == studio::TrackPatchType::sampler;
        }) ||
        std::none_of(catalog.begin(), catalog.end(), [&](const studio::LibrarySound& item) {
            return item.file == file && item.bpm == 118 && item.key == "Am";
        }) || !studio::makeDrumLoop(2, 2, {3, 4}).valid())
        return 480;
    auto granular = instrument;
    granular.slices = 0;
    granular.grainMs = 80;
    granular.grainSpeed = 24;
    granular.grainPosition = 43;
    if (!studio.setSampleInstrument(tracks[1].id, granular, studio.revision())) return 484;
    const auto grainPreview = Session::renderSoundPreview(studio.arrangement().tracks[1], {}, rate, 120);
    if (!grainPreview || grainPreview->samples.getMagnitude(0, 0, grainPreview->samples.getNumSamples()) < 0.1f) return 484;
    const auto manifest = folder.getChildFile("Project.udaw");
    const auto reopenedProject = std::make_unique<Session>();
    auto& reopened = *reopenedProject;
    if (studio.saveProject(manifest).isNotEmpty() || reopened.openProject(manifest).isNotEmpty()) return 481;
    const auto loaded = reopened.arrangement();
    if (loaded.tracks[0].guitarRig != rig || loaded.tracks[0].patchMacros != macros ||
        !loaded.tracks[1].sampleInstrument || loaded.tracks[1].sampleInstrument->slices != 0 ||
        loaded.tracks[1].sampleInstrument->grainMs != granular.grainMs ||
        loaded.tracks[1].sampleInstrument->grainSpeed != granular.grainSpeed ||
        loaded.tracks[1].sampleInstrument->grainPosition != granular.grainPosition ||
        loaded.midiClips.size() != 2 || !loaded.midiClips[0].steps || *loaded.midiClips[0].steps != design ||
        loaded.midiClips[1].drummer != designEdit.drummer)
        return 482;
    const auto exportMidi = folder.getChildFile("Editable loop.mid");
    MidiPattern loop;
    if (reopened.exportMidi(exportMidi, stepId).isNotEmpty() || Session::readMidiLoop(exportMidi, loop).isNotEmpty() ||
        std::none_of(loop.notes.begin(), loop.notes.end(), [](const MidiNote& note) { return note.key == 38; }))
        return 483;
    auto mix = loaded.tracks[2].mix;
    mix.muted = true;
    reopened.setTrackMix(2, mix);
    reopened.seek(0.25);
    reopened.togglePlayback();
    if (!reopened.previewAudio(dry, true)) return 486;
    juce::AudioBuffer<float> output(2, 4096);
    for (int block = 0; block < 2; ++block)
    {
        tick(reopened, output, 4096);
        if (output.getMagnitude(0, 0, 4096) > 1e-6f) return 486;
    }
    tick(reopened, output, 4096);
    if (output.getMagnitude(0, 0, 3808) > 1e-6f || output.getMagnitude(0, 3808, 288) < 0.005f)
        return 486;
    reopened.stop();
    mix.muted = false;
    reopened.setTrackMix(2, mix);
    reopened.seek(1.5);
    if (reopened.record({{2, 0, {}, true}}, 0).isNotEmpty()) return 484;
    reopened.playInstrumentPad(tracks[2].id, juce::MidiMessage::noteOn(10, 50, static_cast<juce::uint8>(100)));
    tick(reopened, output, 2048);
    reopened.playInstrumentPad(tracks[2].id, juce::MidiMessage::noteOff(10, 50));
    tick(reopened, output, 2048);
    std::vector<int> recorded;
    if (reopened.finishRecording(recorded).isNotEmpty() || recorded != std::vector{2}) return 487;
    const auto notes = reopened.arrangement().midiClips.back().pattern->notes;
    if (notes.size() != 1 || notes.front().key != 50) return 485;
    return 0;
}
}
