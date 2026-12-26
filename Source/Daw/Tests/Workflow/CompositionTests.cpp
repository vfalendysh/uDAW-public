#include "WorkflowCases.h"
#include "../../Session.h"
#include "../../AutoPiano.h"
#include "../../ChordDetection.h"
#include "../../Mixer.h"
#include <cmath>
#include <iostream>

namespace workflow_tests
{
int exerciseExportHeadroom(const juce::File& root)
{
    auto session = std::make_unique<Session>();
    auto signal = std::make_shared<AudioSource>();
    signal->name = "Headroom";
    signal->rate = 48000;
    signal->samples.setSize(2, 4800);
    juce::FloatVectorOperations::fill(signal->samples.getWritePointer(0), 0.75f, 4800);
    juce::FloatVectorOperations::fill(signal->samples.getWritePointer(1), -0.625f, 4800);
    Session::buildPeaks(*signal);
    int clip = -1;
    if (session->pasteClip({signal, 0, 0, 0.1, 2}, 0, 0, clip).isNotEmpty()) return 1401;
    const auto verify = [&](const juce::File& file, bool floating) {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
        juce::AudioBuffer<float> frame(2, 1);
        return reader && reader->usesFloatingPointData == floating && reader->read(&frame, 0, 1, 100, true, true) &&
            near(frame.getSample(0, 0), floating ? 1.5 : 1.0) && near(frame.getSample(1, 0), floating ? -1.25 : -1.0);
    };
    const auto file = root.getChildFile("Headroom.wav");
    juce::File stems;
    if (session->exportWav(file, 48000, 32).isNotEmpty() || !verify(file, true) ||
        session->exportWav(file, 48000, 24).isNotEmpty() || !verify(file, false) ||
        session->exportStems(root, {}, {}, 48000, 32, stems).isNotEmpty() ||
        !verify(stems.getChildFile("01 Headroom.wav"), true)) return 1402;
    for (const auto targetRate : {44100, 96000})
    {
        const auto selection = root.getChildFile("Range.wav");
        const TimeRange range {0.025, 0.075};
        Session::ExportRequest job;
        if (session->exportWav(file, targetRate, 32).isNotEmpty() ||
            session->prepareExport(job, selection, targetRate, 32, ExportFormat::wav, false, {}, range).isNotEmpty() ||
            job.run().isNotEmpty()) return 1414;
        juce::WavAudioFormat wav;
        const auto read = [&](const juce::File& path) {
            return std::unique_ptr<juce::AudioFormatReader>(wav.createReaderFor(path.createInputStream().release(), true));
        };
        auto whole = read(file), part = read(selection);
        const auto begin = std::llround(range.start * targetRate);
        const auto count = static_cast<int>(std::llround(range.end * targetRate) - begin);
        juce::AudioBuffer<float> reference(2, count), actual(2, count);
        if (!whole || !part || part->lengthInSamples != count || !whole->read(&reference, 0, count, begin, true, true) ||
            !part->read(&actual, 0, count, 0, true, true)) return 1414;
        for (int ch = 0; ch < 2; ++ch)
        {
            actual.addFrom(ch, 0, reference, ch, 0, count, -1);
            if (actual.getMagnitude(ch, 0, count) > 0.00001f) return 1414;
        }
    }
    return 0;
}

int exerciseMidi(const juce::File& root)
{
    Session studio;
    if (studio.addTrack({}, true) != 0)
        return 181;
    auto track = studio.arrangement().tracks.front();
    track.midiInput = "test-midi-device";
    track.midiInputName = "Test keyboard";
    if (!studio.setTrackSettings(0, track))
        return 182;
    studio.setMidiMonitorTracks({track.id});
    juce::AudioBuffer<float> output(2, 4096);
    const auto note = juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(101));
    studio.receiveMidi("other device", note);
    tick(studio, output, 1024);
    if (!near(output.getMagnitude(0, 0, 1024), 0))
        return 183;
    studio.receiveMidi(track.midiInput, note);
    tick(studio, output, 1024);
    if (output.getMagnitude(0, 0, 1024) < 0.05f)
        return 184;
    studio.receiveMidi(track.midiInput, juce::MidiMessage::noteOff(1, 60));
    studio.stop();
    if (studio.record({{0, 0, {}, true}}, 1).isNotEmpty())
        return 185;
    studio.receiveMidi(track.midiInput, juce::MidiMessage::noteOn(1, 72, static_cast<juce::uint8>(90)));
    for (int until = 96000; until > 0; until -= 4096)
        tick(studio, output, std::min(until, 4096));
    studio.receiveMidi(track.midiInput, note);
    tick(studio, output, 4096);
    studio.receiveMidi(track.midiInput, juce::MidiMessage::controllerEvent(1, 64, 127));
    studio.receiveMidi(track.midiInput, juce::MidiMessage::noteOff(1, 60));
    tick(studio, output, 4096);
    studio.receiveMidi(track.midiInput, juce::MidiMessage::controllerEvent(1, 64, 0));
    tick(studio, output, 4096);
    studio.requestRecordingStop();
    tick(studio, output, 4096);
    std::vector<int> recorded;
    if (studio.finishRecording(recorded).isNotEmpty() || recorded != std::vector{0})
        return 186;
    auto clip = studio.arrangement().midiClips.front();
    if (clip.pattern->notes.size() != 1 || clip.pattern->controls.size() != 2 ||
        clip.pattern->notes.front().key != 60 || clip.pattern->notes.front().velocity != 101 ||
        !near(clip.pattern->notes.front().length, 4096.0 / 24000))
        return 187;
    clip.length *= 2;
    if (!studio.putMidiClip(clip) || !studio.separateMidiRepeats(clip.id) ||
        studio.arrangement().midiClips.size() != 2 || !studio.undo() ||
        studio.arrangement().midiClips.size() != 1)
        return 188;
    const auto cut = clip.beat + clip.pattern->notes.front().length / 2;
    const auto rightId = studio.splitMidiClip(clip.id, cut * 0.5);
    const auto split = studio.arrangement().midiClips;
    if (!rightId || split.size() != 2 || split.front().id != clip.id || split.back().id != *rightId ||
        !near(split.front().end(), cut) || !near(split.back().beat, cut) || !near(split.back().end(), clip.end()) ||
        split.front().pattern->notes.size() != 1 || split.back().pattern->notes.size() != 2 ||
        !near(split.back().pattern->notes.front().beat, 0) ||
        !near(split.front().pattern->notes.front().length + split.back().pattern->notes.front().length,
              clip.pattern->notes.front().length) ||
        !studio.undo() || studio.arrangement().midiClips.front().pattern != clip.pattern)
        return 194;
    studio.setTempo(90);
    const auto project = root.getChildFile("MIDI").getChildFile("Instrument.mydaw");
    const auto midi = root.getChildFile("Performance.mid");
    const auto wave = root.getChildFile("Instrument mix.wav");
    {
        Session stems;
        stems.addTrack({}, true);
        stems.addTrack({}, true);
        const auto rows = stems.arrangement().tracks;
        auto pattern = std::make_shared<MidiPattern>();
        pattern->notes = {{0, 3, 64, 100, 1}};
        if (!stems.putMidiClip({juce::Uuid{}, rows[0].id, "Lead", 2, 4, pattern}) ||
            !stems.putMidiClip({juce::Uuid{}, rows[1].id, "Harmony", 2, 4, pattern}))
            return 256;
        const auto selected = root.getChildFile("One track.mid");
        if (stems.exportMidi(selected, {}, rows[1].id, {1.5, 3.5}).isNotEmpty())
            return 257;
        const auto stream = selected.createInputStream();
        juce::MidiFile decoded;
        if (!stream || !decoded.readFrom(*stream) || decoded.getNumTracks() != 2)
            return 258;
        const auto* notes = decoded.getTrack(1);
        int on = 0, off = 0;
        for (const auto* item : *notes)
        {
            const auto& event = item->message;
            on += event.isNoteOn() && event.getTimeStamp() == 0;
            off += event.isNoteOff() && event.getTimeStamp() == 1920;
        }
        if (on != 1 || off != 1 || decoded.getLastTimestamp() != 3840)
            return 259;
    }
    if (studio.saveProject(project).isNotEmpty() || studio.exportMidi(midi).isNotEmpty() || studio.exportWav(wave).isNotEmpty())
        return 189;
    Session reopened, exchanged;
    if (reopened.openProject(project).isNotEmpty() || exchanged.importMidi(midi, 0).isNotEmpty())
        return 190;
    const auto saved = reopened.arrangement();
    if (saved.bpm != 90 || !saved.tracks.front().isMidi || saved.tracks.front().midiInput != track.midiInput ||
        saved.midiClips.size() != 1 || saved.midiClips.front().id != clip.id ||
        saved.midiClips.front().pattern->notes != clip.pattern->notes ||
        saved.midiClips.front().pattern->controls != clip.pattern->controls)
        return 191;
    if (exchanged.arrangement().midiClips.front().pattern->notes.size() != 2)
        return 192;
    auto synthTrack = reopened.arrangement().tracks.front();
    auto patch = SynthSettings::preset(3);
    patch.cutoff = 3580;
    patch.layers[0] = {3, -12, 40};
    patch.layers[1] = {1, 7, 25};
    patch.transpose = 5;
    patch.frequencyModulation = true;
    synthTrack.synth = patch;
    const auto synthProject = root.getChildFile("Synth").getChildFile("Patch.mydaw");
    if (!reopened.setTrackSettings(0, synthTrack) || reopened.saveProject(synthProject).isNotEmpty() ||
        exchanged.openProject(synthProject).isNotEmpty() || exchanged.arrangement().tracks.front().synth != patch)
        return 177;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(wave.createInputStream().release(), true));
    if (!reader || !reader->read(&output, 0, 4096, 0, true, true) || output.getMagnitude(0, 0, 4096) < 0.05f)
        return 193;
    return 0;
}

int exerciseDrummer(const juce::File& root, const juce::File& audio)
{
    Session studio;
    if (studio.importAudio(audio, 2).isNotEmpty() || studio.addTrack({}, true) != 1)
        return 205;
    auto backing = studio.arrangement();
    const auto drummer = backing.tracks[1].id;
    const std::atomic<bool> cancelled {false};
    DrummerOptions options {1, 4, 2, true, true, false};
    if (Drummer::endBarForContent(backing) != 3) return 760;
    {
        auto preview = backing;
        auto previewOptions = options;
        previewOptions.firstBar = 2;
        previewOptions.bars = 2;
        previewOptions.followMix = false;
        const TimeRange previewRange {2, 6};
        auto part = Drummer::generate(preview, rate, drummer, previewOptions, cancelled);
        if (!Drummer::prepareSongPreview(preview, drummer, previewOptions, std::move(part)) ||
            !studio.setDrummerSongPreview(std::move(preview), drummer, previewRange, 1.0f))
            return 764;
        juce::AudioBuffer<float> mixed(2, 2400), quiet(2, 2400);
        studio.seek(12);
        if (!studio.startDrummerSongPlayback() || studio.position() != previewRange.start) return 765;
        tick(studio, mixed, 2400);
        if (!studio.isPlaying() || studio.position() <= 2) return 765;
        const auto beforeSwitch = studio.position();
        auto changed = backing;
        previewOptions.style = 9;
        part = Drummer::generate(changed, rate, drummer, previewOptions, cancelled);
        if (!Drummer::prepareSongPreview(changed, drummer, previewOptions, std::move(part)) ||
            !studio.setDrummerSongPreview(std::move(changed), drummer, previewRange, 1.0f) ||
            !studio.isPlaying() || studio.position() != beforeSwitch)
            return 769;
        studio.setDrummerSongPreviewGain(0);
        studio.seek(2);
        tick(studio, quiet, 2400);
        if (quiet.getMagnitude(0, 0, 2400) <= 0.015f) return 766;
        mixed.addFrom(0, 0, quiet, 0, 0, 2400, -1);
        if (mixed.getMagnitude(0, 0, 2400) <= 0.05f) return 767;
        const auto pausedAt = studio.position();
        studio.togglePlayback();
        tick(studio, quiet, 2400);
        studio.clearDrummerSongPreview();
        if (studio.isPlaying() || studio.position() != pausedAt || studio.revision() != backing.revision ||
            studio.arrangement().midiClips != backing.midiClips || studio.arrangement().tracks[1].drumKit)
            return 768;
        studio.stop();
    }
    {
        const auto empty = std::make_unique<Session>();
        if (empty->addTrack({}, true) != 0 || empty->startDrummerSongPlayback()) return 786;
        empty->setRange({0, 1});
        empty->setLoopEnabled(true);
        auto preview = empty->arrangement();
        const auto track = preview.tracks.front().id;
        auto settings = options;
        settings.firstBar = 3;
        settings.bars = 1;
        settings.followMix = false;
        auto part = Drummer::generate(preview, rate, track, settings, cancelled);
        const TimeRange previewRange {4, 6};
        if (Drummer::prepareSongPreview(preview, track, settings, {}) ||
            !Drummer::prepareSongPreview(preview, track, settings, std::move(part)) ||
            !empty->setDrummerSongPreview(std::move(preview), track, previewRange, 1.0f) ||
            !empty->startDrummerSongPlayback()) return 787;
        juce::AudioBuffer<float> sound(2, 2400);
        tick(*empty, sound, 2400);
        if (sound.getMagnitude(0, 0, 2400) <= 0.05f || empty->position() <= 4 || !empty->loopEnabled()) return 788;
        empty->stop();
        empty->clearDrummerSongPreview();
        if (empty->startDrummerSongPlayback() || !empty->loopEnabled() || !empty->arrangement().midiClips.empty()) return 789;
    }
    {
        auto timeline = backing;
        timeline.clips.front().start = 4.0 - timeline.clips.front().duration() + 0.25 / rate;
        if (Drummer::endBarForContent(timeline) != 3) return 763;
        auto take = timeline.clips.front();
        take.lane = 1;
        take.start = 100;
        timeline.clips.push_back(take);
        timeline.midiClips.push_back({juce::Uuid{}, drummer, "Backing", 10, 3, std::make_shared<MidiPattern>()});
        if (Drummer::endBarForContent(timeline) != 5) return 761;
    }
    if (Drummer::prepareBacking(backing, rate, drummer).isNotEmpty())
        return 206;
    {
        auto previewOptions = options;
        previewOptions.firstBar = 2;
        const auto preview = Drummer::renderPreview(backing, backing.tracks[1], rate, previewOptions, cancelled);
        const std::atomic<bool> stop {true};
        if (!preview || preview->samples.getMagnitude(0, 0, 2400) <= 0.09f ||
            Drummer::renderPreview(backing, backing.tracks[1], rate, previewOptions, stop))
            return 762;
    }
    auto part = Drummer::generate(backing, rate, drummer, options, cancelled);
    if (part.size() != 1 || part.front().beat != 4 || !part.front().pattern->valid() ||
        part.front().pattern->notes.empty() || part.front().pattern->notes.front().key != 36)
        return 207;
    if (studio.installDrumPatterns(drummer, options, part, backing.revision).isNotEmpty() ||
        !studio.arrangement().tracks[1].drumKit ||
        studio.installDrumPatterns(drummer, options, part, studio.revision()).isEmpty())
        return 208;
    options.replace = true;
    options.followMix = false;
    options.style = 0;
    part = Drummer::generate(backing, rate, drummer, options, cancelled);
    if (part.size() != 4 || !part.back().name.contains("Fill") ||
        studio.installDrumPatterns(drummer, options, part, studio.revision()).isNotEmpty())
        return 209;
    const auto path = root.getChildFile("Drummer").getChildFile("Drums.mydaw");
    Session reopened;
    if (studio.saveProject(path).isNotEmpty() || reopened.openProject(path).isNotEmpty() ||
        !reopened.arrangement().tracks[1].drumKit || reopened.arrangement().midiClips.size() != 4 ||
        !reopened.undo() || reopened.arrangement().midiClips.size() != 1)
        return 210;
    auto solo = studio.arrangement();
    solo.tracks[0].mix.muted = true;
    Mixer mixer(rate, solo.tracks.size());
    juce::AudioBuffer<float> output(2, 2400);
    mixer.render(solo, output.getArrayOfWritePointers(), 2, 2400, 0);
    return output.getMagnitude(0, 0, 2400) > 0.09f ? 0 : 211;
}

int exerciseAutoBass()
{
    Session studio;
    for (int i = 0; i < 3; ++i)
        if (studio.addTrack({}, true) != i) return 212;
    const auto tracks = studio.arrangement().tracks;
    auto chords = std::make_shared<MidiPattern>();
    chords->notes = {{0, 2, 60, 99, 1}, {0, 2, 64, 100, 1}, {0, 2, 67, 101, 1},
                     {2, 2, 62, 96, 1}, {2, 2, 65, 99, 1}, {2, 2, 69, 101, 1}};
    auto drums = std::make_shared<MidiPattern>();
    drums->notes = {{0, 0.1, 36, 105, 10}, {1.5, 0.1, 36, 95, 10}, {3, 0.1, 35, 95, 10}};
    if (!studio.putMidiClip({juce::Uuid{}, tracks[0].id, "Piano", 0, 4, chords}) ||
        !studio.putMidiClip({juce::Uuid{}, tracks[1].id, "Kicks", 0, 4, drums}))
        return 213;
    AutoBassOptions options;
    options.harmony = tracks[0].id;
    options.groove = tracks[1].id;
    options.bars = 1;
    if (studio.createBass(tracks[2].id, options).isNotEmpty())
        return 214;
    const auto project = studio.arrangement();
    const auto& notes = project.midiClips.back().pattern->notes;
    if (notes.size() != 3 || notes[0].key != 36 || notes[1].beat != 1.5 || notes[2].beat != 3 || notes[2].key != 38 ||
        project.tracks.back().synth != SynthSettings::preset(0) || project.midiClips.front().pattern != chords)
        return 215;
    if (!studio.undo() || studio.arrangement().midiClips.size() != 2 || studio.arrangement().tracks.back().synth)
        return 216;
    auto harmony = studio.arrangement().midiClips.front();
    harmony.transpose = 2;
    TempoChange section {1, 120, {4, 4}};
    section.overrides.transpose = 3;
    if (!studio.putMidiClip(harmony) || !studio.setFollowSectionTranspose(tracks[0].id, true) ||
        !studio.setTempoChange(1, section) || studio.createBass(tracks[2].id, options).isNotEmpty())
        return 710;
    const auto shifted = studio.arrangement().midiClips.back().pattern;
    return shifted->notes.size() == 3 && shifted->notes[0].key == 41 && shifted->notes[2].key == 43 ? 0 : 711;
}

int exerciseRhythmStyles(const juce::File& root)
{
    Session studio;
    if (studio.addTrack({}, true) != 0 || studio.addTrack({}, true) != 1 ||
        !studio.setChord({0, 0, 0}) || !studio.setChord({2, 5, 7}) ||
        !studio.setChord({4, 7, 1}))
        return 390;
    const auto project = studio.arrangement();
    const auto drummer = project.tracks[0].id, bassist = project.tracks[1].id;
    const std::atomic<bool> cancelled {false};
    DrummerOptions drums;
    drums.bars = 1;
    drums.followMix = false;
    drums.fills = RhythmStyles::noFills;
    AutoBassOptions bass;
    bass.useChords = true;
    bass.bars = 1;
    for (int style = 0; style < RhythmStyles::count; ++style)
    {
        drums.style = style;
        bass.style = style + AutoBassOptions::basicStyles;
        std::vector<std::shared_ptr<const MidiPattern>> drumVariations, bassVariations;
        for (int role = RhythmStyles::main; role < RhythmStyles::variationCount(style); ++role)
        {
            drums.variation = bass.variation = role;
            auto beat = Drummer::generate(project, rate, drummer, drums, cancelled);
            auto low = generateBass(project, bassist, bass);
            if (beat.size() != 1 || low.size() != 1 || beat[0].pattern->notes.empty() || low[0].pattern->notes.empty() ||
                !beat[0].pattern->valid() || !low[0].pattern->valid() ||
                std::any_of(drumVariations.begin(), drumVariations.end(), [&](const auto& p) { return *p == *beat[0].pattern; }) ||
                std::any_of(bassVariations.begin(), bassVariations.end(), [&](const auto& p) { return *p == *low[0].pattern; }))
            {
                std::cerr << "Rhythm style " << RhythmStyles::at(style).name << ", variation " << role << '\n';
                return 391;
            }
            drumVariations.push_back(beat[0].pattern);
            bassVariations.push_back(low[0].pattern);
        }
    }
    drums.style = 49;
    bass.style = drums.style + AutoBassOptions::basicStyles;
    drums.variation = bass.variation = RhythmStyles::chorus;
    drums.bars = 8;
    for (int fills = RhythmStyles::noFills; fills <= RhythmStyles::frequentFills; ++fills)
    {
        drums.fills = fills;
        const auto part = Drummer::generate(project, rate, drummer, drums, cancelled);
        const auto count = std::count_if(part.begin(), part.end(), [](const MidiClip& clip) { return clip.drummer->fill; });
        if (count != fills * 2) return 392;
    }
    drums.bars = bass.bars = 3;
    auto mixedMeter = project;
    mixedMeter.tempoChanges = {{2, 85, {5, 4}}, {3, 173, {12, 8}}};
    const auto measure = [](const auto& clips) {
        return clips.size() == 3 && clips[0].length == 4.0 && clips[1].length == 5.0 && clips[2].length == 6.0 &&
            std::all_of(clips.begin(), clips.end(), [](const auto& clip) { return clip.pattern->valid(); });
    };
    if (!measure(Drummer::generate(mixedMeter, rate, drummer, drums, cancelled)) ||
        !measure(generateBass(mixedMeter, bassist, bass)))
        return 393;
    auto faster = mixedMeter;
    faster.bpm = 240;
    const auto atTempo = Drummer::generate(mixedMeter, rate, drummer, drums, cancelled);
    const auto atFasterTempo = Drummer::generate(faster, rate, drummer, drums, cancelled);
    if (*atTempo[0].pattern != *atFasterTempo[0].pattern ||
        *generateBass(mixedMeter, bassist, bass)[0].pattern != *generateBass(faster, bassist, bass)[0].pattern)
        return 394;
    drums.feel = bass.feel = RhythmStyles::soft;
    const auto softDrums = Drummer::generate(project, rate, drummer, drums, cancelled)[0].pattern;
    const auto softBass = generateBass(project, bassist, bass)[0].pattern;
    drums.feel = bass.feel = RhythmStyles::aggressive;
    const auto drumPart = Drummer::generate(project, rate, drummer, drums, cancelled);
    const auto bassPart = generateBass(project, bassist, bass);
    if (softDrums->notes.front().velocity >= drumPart[0].pattern->notes.front().velocity ||
        softBass->notes.front().velocity >= bassPart[0].pattern->notes.front().velocity ||
        studio.installDrumPatterns(drummer, drums, drumPart, studio.revision()).isNotEmpty() ||
        studio.createBass(bassist, bass).isNotEmpty())
        return 395;
    const auto file = root.getChildFile("Rhythm styles").getChildFile("Drums and Bass.udaw");
    Session reopened;
    if (studio.saveProject(file).isNotEmpty() || reopened.openProject(file).isNotEmpty() ||
        reopened.arrangement().midiClips != studio.arrangement().midiClips ||
        !reopened.undo() || !reopened.undo() || !reopened.arrangement().midiClips.empty() ||
        !reopened.redo() || !reopened.redo() || reopened.arrangement().midiClips != studio.arrangement().midiClips)
        return 396;
    for (int style = 0; style < RhythmStyles::count; ++style)
        if (RhythmStyles::variationGroup(style) == RhythmStyles::VariationGroup::bossa)
        {
            drums.style = style;
            break;
        }
    drums.variation = bass.variation = RhythmStyles::alternateVariation + 2;
    drums.firstBar = bass.firstBar = 5;
    bass.style = drums.style + AutoBassOptions::basicStyles;
    const auto bossa = Drummer::generate(studio.arrangement(), rate, drummer, drums, cancelled);
    if (bossa.empty() || studio.installDrumPatterns(drummer, drums, bossa, studio.revision()).isNotEmpty() ||
        studio.createBass(bassist, bass).isNotEmpty())
        return 397;
    const auto alternate = root.getChildFile("Rhythm variations").getChildFile("Bossa.udaw");
    if (studio.saveProject(alternate).isNotEmpty() ||
        static_cast<int>(juce::JSON::parse(alternate).getProperty("version", 0)) != 59 ||
        reopened.openProject(alternate).isNotEmpty() ||
        reopened.arrangement().midiClips != studio.arrangement().midiClips)
        return 398;
    return 0;
}

int exerciseSections(const juce::File& audio)
{
    Session studio;
    if (studio.importAudio(audio, 0.5).isNotEmpty() || studio.addTrack({}, true) != 1)
        return 217;
    const auto target = studio.arrangement().tracks[1].id;
    auto midi = std::make_shared<MidiPattern>();
    midi->notes.push_back({1, 2, 63, 100, 1});
    const MidiClip phrase {juce::Uuid{}, target, "Phrase", 0, 4, midi};
    if (!studio.putMidiClip(phrase))
        return 218;
    studio.setMarker({"Verse", 0.75, 1.25});
    if (studio.placeSection(0, 6, false).isNotEmpty())
        return 219;
    const auto copy = studio.arrangement();
    if (copy.clips.size() != 2 || copy.clips.back().start != 6 || copy.clips.back().in != 0.25 ||
        copy.midiClips.size() != 2 || copy.midiClips.back().beat != 12 || copy.midiClips.back().id == phrase.id ||
        copy.midiClips.back().pattern->notes.front() != MidiNote{0, 1, 63, 100, 1} ||
        copy.markers.back().name != "Verse Copy" || studio.placeSection(0, 6, true).isEmpty())
        return 220;
    if (studio.placeSection(0, 8, true).isNotEmpty())
        return 221;
    const auto moved = studio.arrangement();
    if (moved.clips.size() != 4 || moved.clips[0].duration() != 0.25 || moved.clips[1].start != 1.25 ||
        moved.midiClips.size() != 4 || moved.midiClips[2].id != phrase.id || moved.midiClips[2].beat != 16 ||
        moved.markers.front().time != 8 || moved.range != TimeRange{8, 8.5})
        return 222;
    return studio.undo() && studio.arrangement().markers.front().time == 0.75 && studio.arrangement().clips == copy.clips ? 0 : 223;
}

int exerciseChords(const juce::File& root)
{
    Session studio;
    if (studio.addTrack({}, true) < 0 || !studio.setChord({2, 2, 1}) ||
        !studio.setChord({0, 0, 0}) || !studio.setChord({4, 0, ChordEvent::noChord}))
        return 224;
    AutoBassOptions bass;
    bass.bars = 2;
    bass.useChords = true;
    const auto id = studio.arrangement().tracks.front().id;
    if (studio.createBass(id, bass).isNotEmpty())
        return 225;
    const auto generated = studio.arrangement().midiClips;
    if (generated.size() != 1 || generated.front().pattern->notes.size() != 2 ||
        generated.front().pattern->notes.front().key != 36 || generated.front().pattern->notes.back().key != 38)
        return 226;
    studio.setMarker({"Verse", 0, 2});
    if (studio.placeSection(0, 8, false).isNotEmpty())
        return 227;
    const auto chords = studio.arrangement().chords;
    if (chords.size() != 6 || chords[3] != ChordEvent{16, 0, 0} || chords[4] != ChordEvent{18, 2, 1})
        return 228;
    const auto legacy = decodeProjectView(juce::JSON::parse(R"({"showThirdEye":true,"thirdEyeGuitar":true})"));
    if (!legacy.showMuse || !legacy.museGuitar || legacy.museWheel ||
        !legacy.inlineLaneOrders.empty() || legacy.reverseMasterAutomation) return 229;
    const auto malformed = decodeProjectView(juce::JSON::parse(R"({
        "reverseMasterAutomation":"true",
        "inlineLaneOrders":[["bad",["tabs"]],["00000000000000000000000000000000",["score"]],
            ["0123456789abcdef0123456789abcdef",["roll","roll",7,"unknown","automation:99","plugin:2:",
                "plugin:bad:mode","score","automation:0"]],["0123456789abcdef0123456789abcdef",["tabs"]]]
    })"));
    if (malformed.reverseMasterAutomation || malformed.inlineLaneOrders.size() != 1 ||
        malformed.inlineLaneOrders.begin()->second != juce::StringArray{"roll", "score", "automation:0"}) return 229;
    ProjectView settings;
    settings.showChords = true;
    settings.showMuse = true;
    settings.museWheel = true;
    settings.inlineLaneOrders[id] = juce::StringArray{"tabs", "automation:2", "score", "roll", "auto-score",
        "plugin:-1:level", "plugin:3:cutoff", "plugin:0123456789abcdef0123456789abcdef:filter:depth"};
    settings.reverseMasterAutomation = true;
    const auto file = root.getChildFile("Chords").getChildFile("Progression.mydaw");
    Session reopened;
    ProjectLoadInfo restored;
    return studio.saveProject(file, true, settings).isEmpty() && reopened.openProject(file, &restored).isEmpty() &&
           restored.view.showMuse && restored.view.museWheel && !restored.view.museGuitar &&
           restored.view.inlineLaneOrders == settings.inlineLaneOrders && restored.view.reverseMasterAutomation &&
           restored.view.showChords && reopened.arrangement().chords == chords && reopened.undo() &&
           reopened.arrangement().chords.size() == 3 ? 0 : 229;
}

int exerciseAudioHarmony(const juce::File& root)
{
    constexpr int rate = 48000;
    const auto path = root.getChildFile("Audio Harmony.wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = path.createOutputStream();
        const auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate)
            .withNumChannels(1).withBitsPerSample(24));
        juce::AudioBuffer<float> audio(1, rate * 2);
        constexpr std::array progression {std::array{48, 52, 55}, std::array{45, 48, 52}};
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto time = (i % rate) / static_cast<double>(rate);
            double sample = 0;
            for (const auto note : progression[static_cast<size_t>(i / rate)])
            {
                const auto phase = juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz(note) * time;
                sample += 0.16 * (std::sin(phase) + 0.36 * std::sin(2 * phase) + 0.17 * std::sin(3 * phase));
            }
            const auto envelope = std::min({1.0, time * 170, (1.0 - time) * 65});
            audio.setSample(0, i, static_cast<float>(sample * envelope));
        }
        if (!writer || !writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()) || !writer->flush()) return 1140;
    }
    Session session;
    if (session.importAudio(path, 0).isNotEmpty() || session.addTrack({}, true) != 1 ||
        !session.setChord({0, 2, 1}) || !session.setChord({6, 7, 0}))
        return 1141;
    const auto project = session.arrangement();
    const std::atomic<bool> noCancel {false}, cancelled {true};
    const auto first = project.tracks[0].id;
    const auto piano = project.tracks[1].id;
    auto result = studio::detectChords(project, first, {}, 2, noCancel);
    if (result.error.isNotEmpty() || result.chords.size() != 2 ||
        result.chords[0].chord != ChordEvent{0, 0, 0} || result.chords[1].chord != ChordEvent{2, 9, 1} ||
        !studio::detectChords(project, first, {}, 2, cancelled).chords.empty())
        return 1142;
    const std::vector<ChordEvent> chords {result.chords[0].chord, result.chords[1].chord};
    if (session.replaceChordRange(result.range, chords, project.revision + 1).isEmpty() ||
        session.replaceChordRange(result.range, chords, project.revision).isNotEmpty())
        return 1143;
    auto expected = chords;
    expected.push_back({4, 2, 1});
    expected.push_back({6, 7, 0});
    if (session.arrangement().chords != expected) return 1144;
    AutoPianoOptions options;
    options.bars = 1;
    if (session.createPiano(piano, options).isNotEmpty() || session.createPiano(piano, options).isEmpty()) return 1145;
    const auto block = session.arrangement().midiClips.front();
    if (block.track != piano || block.beat != 0 || block.length != 4 || block.pattern->notes.size() != 8) return 1146;
    for (const auto& note : block.pattern->notes)
        if (const auto pc = note.key % 12; note.beat < 2 ? pc != 0 && pc != 4 && pc != 7 : pc != 9 && pc != 0 && pc != 4)
            return 1147;
    options.replace = true;
    options.style = 1;
    options.complexity = 80;
    if (session.createPiano(piano, options).isNotEmpty() ||
        session.arrangement().midiClips.front().pattern->notes.size() <= block.pattern->notes.size() ||
        !session.undo() || session.arrangement().midiClips.front() != block ||
        !session.undo() || !session.arrangement().midiClips.empty() ||
        !session.undo() || session.arrangement().chords != project.chords)
        return 1148;
    options.replace = false;
    options.firstBar = 1;
    options.rhythm = first;
    if (session.createPiano(piano, options).isNotEmpty()) return 1163;
    options.firstBar = 2;
    if (session.createPiano(piano, options).isNotEmpty()) return 1164;
    const auto before = session.arrangement();
    const auto& region = before.midiClips.front();
    if (!region.band || region.band->rhythm != first) return 1165;
    auto design = *region.band;
    design.intensity = 25;
    if (session.regenerateBandRegion(region.id, design, before.revision).isNotEmpty()) return 1166;
    const auto after = session.arrangement();
    if (after.midiClips[1] != before.midiClips[1] || after.midiClips.front().id != region.id ||
        after.midiClips.front().pattern->notes.front().velocity >= region.pattern->notes.front().velocity ||
        !session.undo() || session.arrangement().midiClips != before.midiClips)
        return 1167;
    return 0;
}
}
