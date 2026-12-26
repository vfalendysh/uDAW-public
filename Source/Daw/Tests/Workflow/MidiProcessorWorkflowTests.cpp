#include "WorkflowCases.h"
#include "../../Bounce.h"
#include "../../MidiPlayback.h"
#include "../../MidiRandomizer.h"
#include "../../MidiCleanup.h"

namespace workflow_tests
{
namespace
{
using studio::MidiProcessorSettings;
using studio::MidiProcessorSlot;

MidiProcessorSettings settingsFor(MidiProcessorSettings::Tap tap)
{
    MidiProcessorSettings settings;
    settings.tap = tap;
    settings.slots.push_back({juce::Uuid{}, "vendor.unavailable", "preserve this state", false});
    settings.slots.push_back({juce::Uuid{}, MidiProcessorSlot::passthrough, {}, false});
    settings.slots.push_back({juce::Uuid{}, MidiProcessorSlot::testTransform, {}, false});
    return settings;
}

bool routesHeldNotes()
{
    auto settings = settingsFor(MidiProcessorSettings::Tap::processed);
    studio::LiveMidiProcessor live;
    const auto feed = [&](const juce::MidiMessage& message) { return live.process(settings, {4, 8}, message); };
    const auto noteOn = [](int key) { return juce::MidiMessage::noteOn(3, key, static_cast<juce::uint8>(91)); };
    const auto noteOff = [](int key) { return juce::MidiMessage::noteOff(3, key); };
    const auto started = feed(noteOn(60).withTimeStamp(4));
    const auto pedal = juce::MidiMessage::controllerEvent(3, 64, 127).withTimeStamp(4.002);
    const auto unchanged = feed(pedal);
    if (!started || !started->message.isNoteOn() || started->message.getChannel() != 3 ||
        started->message.getNoteNumber() != 72 || started->message.getVelocity() != 91 ||
        !near(started->delay, 0.01) || !near(started->message.getTimeStamp(), 4) ||
        !unchanged || unchanged->message.getControllerNumber() != 64 || unchanged->message.getControllerValue() != 127 ||
        unchanged->message.getChannel() != 3 || unchanged->delay != 0 || !near(unchanged->message.getTimeStamp(), 4.002))
        return false;
    if (feed(noteOn(60)) || feed(noteOff(60))) return false;
    settings.slots.back().bypassed = true;
    const auto released = feed(noteOff(60).withTimeStamp(4.1));
    if (!released || !released->message.isNoteOff() || released->message.getNoteNumber() != 72 ||
        !near(released->delay, 0.01) || !near(released->message.getTimeStamp(), 4.1)) return false;
    const auto plain = feed(noteOn(61));
    if (!plain || plain->message.getNoteNumber() != 61 || plain->delay != 0) return false;
    settings.slots.back().bypassed = false;
    const auto first = feed(noteOn(116));
    if (!first || first->message.getNoteNumber() != 127 || feed(noteOn(117)) || feed(noteOff(116))) return false;
    const auto last = feed(noteOff(117));
    return last && last->message.isNoteOff() && last->message.getNoteNumber() == 127;
}

// Project JSON stores decimal beats. Keep every event and its provenance exact,
// allowing only sub-nanobeat round-off when reading fractional positions.
bool sameTake(MidiClip actual, const MidiClip& expected)
{
    if (!actual.pattern || !expected.pattern ||
        actual.pattern->notes.size() != expected.pattern->notes.size() ||
        actual.pattern->controls.size() != expected.pattern->controls.size()) return false;
    const auto align = [](double& value, double reference) {
        if (near(value, reference, 1.e-10)) value = reference;
    };
    auto pattern = std::make_shared<MidiPattern>(*actual.pattern);
    align(actual.beat, expected.beat);
    align(actual.length, expected.length);
    align(pattern->beats, expected.pattern->beats);
    for (size_t i = 0; i < pattern->notes.size(); ++i)
    {
        align(pattern->notes[i].beat, expected.pattern->notes[i].beat);
        align(pattern->notes[i].length, expected.pattern->notes[i].length);
    }
    for (size_t i = 0; i < pattern->controls.size(); ++i)
        align(pattern->controls[i].beat, expected.pattern->controls[i].beat);
    actual.pattern = std::move(pattern);
    return actual == expected;
}

int exerciseTap(const juce::File& root, MidiProcessorSettings::Tap tap)
{
    const auto processed = tap == MidiProcessorSettings::Tap::processed;
    auto session = std::make_unique<Session>();
    session->setTempo(120);
    if (session->addTrack("Processor capture", true) != 0) return 3041;
    auto track = session->arrangement().tracks.front();
    track.midiInput = "Processor test input";
    track.midiProcessors = settingsFor(tap);
    if (!session->setTrackSettings(0, track)) return 3042;
    session->setMidiMonitorTracks({track.id}, track.id);
    if (session->record({RecordRoute{0, 0, {}, true}}, 0).isNotEmpty()) return 3043;
    juce::AudioBuffer<float> block(2, 512);
    tick(*session, block, 480);
    session->receiveMidi(track.midiInput, juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)));
    tick(*session, block, 120);
    session->receiveMidiForTrack(track.id, juce::MidiMessage::controllerEvent(1, 74, 96));
    session->receiveMidiForTrack(track.id, juce::MidiMessage::pitchWheel(1, 8256));
    session->receiveMidiForTrack(track.id, juce::MidiMessage::noteOn(1, 64, static_cast<juce::uint8>(90)));
    tick(*session, block, 120);
    session->receiveMidiForTrack(track.id, juce::MidiMessage::noteOff(1, 64));
    tick(*session, block, 480);
    session->receiveMidi(track.midiInput, juce::MidiMessage::noteOff(1, 60));
    tick(*session, block, 480);
    tick(*session, block, 480);
    std::vector<int> recorded;
    if (session->finishRecording(recorded).isNotEmpty() || recorded != std::vector{0}) return 3044;
    const auto project = session->arrangement();
    if (project.midiClips.size() != 1) return 3045;
    const auto clip = project.midiClips.front();
    const auto& bits = *clip.pattern;
    const auto delay = processed ? 0.02 : 0.0;
    if (bits.notes.size() != 2 || bits.controls.size() != 2 || !near(bits.notes[0].beat, 0.02 + delay) ||
        !near(bits.notes[1].beat, 0.025 + delay) || !near(bits.notes[1].length, 0.005) ||
        bits.notes[0].key != (processed ? 72 : 60) || bits.notes[1].key != (processed ? 76 : 64) ||
        bits.notes[0].processed != processed || bits.notes[1].processed != processed ||
        !near(bits.controls[0].beat, 0.025) || !near(bits.controls[1].beat, 0.025) ||
        bits.controls[0].status != 0xb0 || bits.controls[0].first != 74 || bits.controls[0].second != 96 ||
        bits.controls[1].status != 0xe0 || bits.controls[1].first != 64 || bits.controls[1].second != 64)
        return 3046;

    auto draft = std::make_shared<MidiPattern>(bits);
    draft->notes[0].key += 1;
    draft->notes.push_back({0.01, 0.009, 58});
    auto edited = clip;
    edited.pattern = draft;
    if (!session->editMidiClips({edited}, {}, project.revision) || !session->undo() ||
        session->arrangement().midiClips.front() != clip || !session->redo()) return 3047;
    const auto folder = root.getChildFile(processed ? "Processed MIDI tap" : "Raw MIDI tap");
    const auto saved = folder.getChildFile("Project.udaw");
    if (session->saveProject(saved).isNotEmpty()) return 3048;
    session = std::make_unique<Session>();
    if (session->openProject(saved).isNotEmpty()) return 3049;
    const auto reopened = session->arrangement();
    if (reopened.tracks.size() != 1 || reopened.midiClips.size() != 1 ||
        reopened.tracks.front().midiProcessors != track.midiProcessors ||
        MidiProcessorSlot::known(reopened.tracks.front().midiProcessors.slots.front().type))
    {
        std::fprintf(stderr, "MIDI chain or unknown slot changed after reload (processed=%d)\n", int(processed));
        return 3050;
    }
    if (!sameTake(reopened.midiClips.front(), edited))
    {
        std::fprintf(stderr, "MIDI clip changed after reload (processed=%d)\n", int(processed));
        return 3050;
    }

    const auto path = folder.getChildFile("Processor timing.mid");
    if (session->exportMidi(path, {}, track.id).isNotEmpty()) return 3051;
    const auto stream = path.createInputStream();
    juce::MidiFile midi;
    if (!stream || !midi.readFrom(*stream) || midi.getNumTracks() != 2) return 3052;
    std::vector<std::pair<int, int>> starts;
    for (const auto* event : *midi.getTrack(1))
        if (event->message.isNoteOn())
            starts.emplace_back(event->message.getNoteNumber(), juce::roundToInt(event->message.getTimeStamp()));
    if (starts != std::vector<std::pair<int, int>>{{70, 29}, {73, 38}, {76, 43}}) return 3053;

    InstrumentBounce bounce;
    if (session->prepareInstrumentBounce(track.id, false, bounce).isNotEmpty()) return 3054;
    bounce.render();
    if (!bounce.source || bounce.source->samples.getNumSamples() < 1440 ||
        bounce.source->samples.getMagnitude(0, 0, 700) > 0.00001f ||
        bounce.source->samples.getMagnitude(0, 750, 690) < 0.001f) return 3055;
    return 0;
}

int quantizedTake(const juce::File& root, MidiProcessorSettings::Tap tap)
{
    auto session = std::make_unique<Session>();
    session->setTempo(120);
    if (!session->setTempoChange(2, TempoChange{2, 60}) || session->addTrack("Live quantize", true) != 0) return 3060;
    auto track = session->arrangement().tracks.front();
    track.midiInput = "Grid input";
    track.midiProcessors.tap = tap;
    track.midiProcessors.slots.push_back({juce::Uuid{}, MidiProcessorSlot::quantize, "1/16", false});
    if (!session->setTrackSettings(0, track)) return 3061;
    session->setMidiMonitorTracks({track.id}, track.id);
    if (session->record({RecordRoute{0, 0, {}, true}}, 0).isNotEmpty()) return 3062;
    juce::AudioBuffer<float> block(2, 480);
    const auto advance = [&](int count) { while (count-- > 0) tick(*session, block, 480); };
    const auto play = [&](int key) {
        session->receiveMidi(track.midiInput, juce::MidiMessage::noteOn(1, key, static_cast<juce::uint8>(100)));
        advance(4);
        session->receiveMidi(track.midiInput, juce::MidiMessage::noteOff(1, key));
    };
    advance(195);
    play(60); // 1.95 s -> 2 s at the tempo change
    advance(6);
    play(64); // 2.05 s -> 2.25 s on the slower grid
    advance(31);
    std::vector<int> recorded;
    if (session->finishRecording(recorded).isNotEmpty() || recorded != std::vector{0}) return 3063;
    const bool processed = tap == MidiProcessorSettings::Tap::processed;
    const auto folder = root.getChildFile(processed ? "Quantized take" : "Unquantized take");
    const auto saved = folder.getChildFile("Project.udaw");
    if (session->saveProject(saved).isNotEmpty()) return 3064;
    session = std::make_unique<Session>();
    if (session->openProject(saved).isNotEmpty()) return 3065;
    const auto project = session->arrangement();
    if (project.midiClips.size() != 1 || project.tracks.front().midiProcessors != track.midiProcessors) return 3066;
    const auto& notes = project.midiClips.front().pattern->notes;
    if (notes.size() != 2 || notes[0].processed != processed || notes[1].processed != processed ||
        !near(notes[0].beat, processed ? 4.0 : 3.9) || !near(notes[0].length, processed ? 0.04 : 0.08) ||
        !near(notes[1].beat, processed ? 4.25 : 4.05) || !near(notes[1].length, 0.04)) return 3067;

    const auto file = folder.getChildFile("Quantize.mid");
    if (session->exportMidi(file, {}, track.id).isNotEmpty()) return 3068;
    const auto input = file.createInputStream();
    juce::MidiFile midi;
    if (!input || !midi.readFrom(*input) || midi.getNumTracks() != 2) return 3069;
    std::vector<int> starts;
    for (const auto* event : *midi.getTrack(1))
        if (event->message.isNoteOn()) starts.push_back(juce::roundToInt(event->message.getTimeStamp()));
    if (starts != std::vector<int>{3840, 4080}) return 3070;
    InstrumentBounce bounce;
    if (session->prepareInstrumentBounce(track.id, false, bounce).isNotEmpty()) return 3071;
    bounce.render();
    if (!bounce.source || bounce.source->samples.getNumSamples() < 109000 ||
        bounce.source->samples.getMagnitude(0, 0, 95999) > 0.00001f ||
        bounce.source->samples.getMagnitude(0, 96000, 1000) < 0.001f) return 3072;
    return 0;
}

bool quantizeGrid()
{
    const TempoMap timing{120, {}, {}};
    MidiProcessorSettings rack;
    rack.slots.push_back({juce::Uuid{}, MidiProcessorSlot::quantize, "1/8T", false});
    studio::LiveMidiProcessor live;
    const auto on = juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100));
    const auto off = juce::MidiMessage::noteOff(1, 60);
    const auto feed = [&](double q, const juce::MidiMessage& msg) {
        return live.process(rack, {timing.midiTimeAtQuarter(q), q, {}, &timing}, msg);
    };
    const auto started = feed(0.1, on);
    rack.slots.front().bypassed = true;
    const auto ended = feed(0.2, off);
    if (!started || !ended || !near(started->delay, 1.0 / 6 - 0.05) || started->delay != ended->delay) return false;
    const auto dry = feed(0.4, on);
    live.clear();
    rack.slots.front().bypassed = false;
    const auto exact = feed(2.0 / 3, on);
    return dry && dry->delay == 0 && exact && near(exact->delay, 0, 1.e-10);
}

bool cleanupWorkflow(const juce::File& root)
{
    using namespace studio::cleanup;
    const auto fail = [](int line) {
        std::fprintf(stderr, "Clean Up MIDI failed at MidiProcessorWorkflowTests.cpp:%d\n", line);
        return false;
    };
    auto session = std::make_unique<Session>();
    if (session->addTrack("Voice", true) != 0) return fail(__LINE__);
    const auto trackId = session->arrangement().tracks.front().id;
    juce::Uuid clip;
    MidiPattern phrase;
    phrase.notes = {{0, .25, 60}, {.5, .25, 96, 95, 1, 100, 0, true}, {1, .25, 60},
                    {1.5, .25, 61}, {2, .25, 62}, {2.5, .01, 71}, {3, .25, 70, 4}};
    phrase.controls = {{0, 0xb0, 1, 45}};
    if (!session->placeLoopPattern("Voice", phrase, 0, trackId, false, session->revision(), clip)) return fail(__LINE__);
    auto project = session->arrangement();
    const auto& track = project.tracks.front();
    Options options;
    options.key = {0, 0};
    options.minimumMs = 30;
    options.velocity = 10;
    options.scope = Scope::clips;
    if (!process(project, track, options, {}).replacements.empty()) return fail(__LINE__);
    const auto result = process(project, track, options, {clip});
    if (result.corrected != 1 || result.removed != 2 || result.replacements.size() != 1 ||
        result.audition(false).notes.size() != 7 || result.audition(true).notes.size() != 5 ||
        !result.audition(true).valid()) return fail(__LINE__);
    auto expected = phrase;
    expected.notes.resize(5);
    expected.notes[1].key = 60;
    if (*result.replacements[0].pattern != expected || *project.midiClips.front().pattern != phrase ||
        !session->editMidiClips(result.replacements, {}, project.revision) ||
        session->editMidiClips(result.replacements, {}, project.revision) ||
        !session->undo() || *session->arrangement().midiClips.front().pattern != phrase ||
        !session->redo() || *session->arrangement().midiClips.front().pattern != expected) return fail(__LINE__);
    std::atomic<bool> cancel {false};
    const auto audio = studio::randomizer::render(session->arrangement(), 0, 48000, cancel);
    if (!audio || audio->samples.getMagnitude(0, 0, audio->samples.getNumSamples()) < 0.001f) return fail(__LINE__);
    const auto folder = root.getChildFile("Clean Up MIDI");
    const auto file = folder.getChildFile("Project.udaw");
    SongMetadata tags;
    tags.detectKey = true;
    if (!session->updateProjectSettings("Cleaned", false, tags) || session->saveProject(file).isNotEmpty()) return fail(__LINE__);
    session = std::make_unique<Session>();
    if (session->openProject(file).isNotEmpty() || session->projectSongMetadata() != tags ||
        *session->arrangement().midiClips.front().pattern != expected) return fail(__LINE__);
    MidiPattern imported;
    const auto path = folder.getChildFile("Clean.mid");
    if (session->exportMidi(path, clip, {}).isNotEmpty() || Session::readMidiLoop(path, imported).isNotEmpty() ||
        imported.notes.size() != expected.notes.size() || imported.notes[1].key != 60) return fail(__LINE__);

    options.scope = Scope::range;
    project.range = {project.timing().timeAtQuarter(1.5), project.timing().timeAtQuarter(2)};
    options.outside = Action::remove;
    options.preservePassing = false;
    const auto selection = process(project, track, options, {});
    if (selection.removed != 1 || selection.corrected || selection.marks.size() != 1) return fail(__LINE__);
    auto& test = project.midiClips.front();
    test.length = 8;
    if (process(project, track, options, {}).skipped != 1) return fail(__LINE__);
    test.length = 4;
    options.scope = Scope::track;
    test.patternLink = juce::Uuid{};
    if (process(project, track, options, {}).skipped != 1) return fail(__LINE__);
    test.patternLink = juce::Uuid::null();
    options = {};
    phrase.notes = {{0, .25, 60}, {.5, .25, 96}, {.5, .25, 64}, {1, .25, 60},
                    {1.5, .25, 96}, {2, .25, 96}, {2.5, .25, 96}};
    test.pattern = std::make_shared<MidiPattern>(phrase);
    if (!process(project, track, options, {}).replacements.empty()) return fail(__LINE__);
    phrase.notes = {{0, 1, 60}, {0, .25, 60, 115}, {.5, .75, 60}, {.5, .25, 60, 100, 2}};
    test.pattern = std::make_shared<MidiPattern>(phrase);
    options.overlap = Overlap::trim;
    const auto trimmed = process(project, track, options, {});
    if (trimmed.removed != 1 || trimmed.corrected != 1 || trimmed.replacements[0].pattern->notes[0].length != .5 ||
        trimmed.replacements[0].pattern->notes[0].velocity != 115) return fail(__LINE__);
    options.overlap = Overlap::merge;
    const auto merged = process(project, track, options, {});
    if (merged.removed != 2 || merged.replacements[0].pattern->notes[0].length != 1.25) return fail(__LINE__);
    test.transpose = 1;
    options.key = {0, 0};
    const auto moved = process(project, track, options, {});
    return moved.corrected == 2 && moved.replacements[0].pattern->notes[0].key == 59;
}

bool randomizerWorkflow(const juce::File& root)
{
    const auto failed = [](int line) {
        std::fprintf(stderr, "Randomizer workflow failed at MidiProcessorWorkflowTests.cpp:%d\n", line);
        return false;
    };
    using namespace studio::randomizer;
    Settings settings;
    settings.key = {3, 3};
    settings.seed = 419;
    settings.bars = 8;
    auto session = std::make_unique<Session>();
    if (session->addTrack("Randomizer", true) != 0 ||
        !session->setTempoChange(2, TempoChange{2, 95, {3, 4}})) return failed(__LINE__);
    auto project = session->arrangement();
    const auto track = project.tracks.front().id;
    const auto lengths = barLengths(project.timing(), 1);
    if (!near(lengths[0], 4) || !near(lengths.back(), 3)) return failed(__LINE__);
    const auto phrase = compose(settings, lengths);
    if (!phrase.valid() || phrase.notes.empty() || phrase != compose(settings, lengths) ||
        !near(phrase.beats, project.timing().quarterAtBar(9))) return failed(__LINE__);
    for (const auto& note : phrase.notes)
        if (!note.processed || !settings.key.contains(note.key) || note.beat + note.length > phrase.beats) return failed(__LINE__);
    ++settings.seed;
    if (compose(settings, lengths) == phrase) return failed(__LINE__);
    settings.density = 100;
    if (compose(settings, lengths).notes.size() != static_cast<size_t>(phrase.beats * 4)) return failed(__LINE__);
    settings.density = 0;
    if (compose(settings, lengths).notes.size() != 8) return failed(__LINE__);
    juce::Uuid clip;
    if (!session->placeLoopPattern("MIDI Randomizer", phrase, 0, track, false, project.revision, clip) ||
        session->placeLoopPattern("Stale", phrase, 0, track, false, project.revision, clip) ||
        !session->undo() || !session->arrangement().midiClips.empty() || !session->redo()) return failed(__LINE__);
    const std::atomic<bool> running {false}, cancelled {true};
    const auto audition = render(session->arrangement(), 0, 48000, running);
    if (!audition || audition->samples.getMagnitude(0, 0, audition->samples.getNumSamples()) < 0.001f ||
        render(session->arrangement(), 0, 48000, cancelled)) return failed(__LINE__);
    PreviewCache cache;
    PreviewKey previewKey {phrase, 48000, session->revision()};
    int renders = 0;
    const auto previewAudio = [&](const PreviewKey& key) {
        if (auto cached = cache.find(key)) return cached;
        ++renders;
        auto audio = render(session->arrangement(), 0, key.rate, running);
        cache.store(key, audio);
        return audio;
    };
    const auto first = previewAudio(previewKey);
    if (!first || previewAudio(previewKey) != first || renders != 1) return failed(__LINE__);
    auto changed = previewKey;
    ++changed.instrumentChanges;
    if (cache.find(changed)) return failed(__LINE__);
    changed = previewKey;
    ++changed.revision;
    if (cache.find(changed)) return failed(__LINE__);
    changed = previewKey;
    changed.rate = 44100;
    if (!previewAudio(changed) || renders != 2 || cache.find(previewKey)) return failed(__LINE__);
    changed.pattern = compose(settings, lengths);
    if (cache.find(changed)) return failed(__LINE__);
    auto large = std::make_shared<AudioSource>();
    large->samples.setSize(2, 4 * 1024 * 1024 + 1);
    cache.store(previewKey, large);
    if (cache.find(previewKey)) return failed(__LINE__);

    const auto folder = root.getChildFile("MIDI Randomizer");
    const auto file = folder.getChildFile("Project.udaw");
    if (session->saveProject(file).isNotEmpty()) return failed(__LINE__);
    session = std::make_unique<Session>();
    if (session->openProject(file).isNotEmpty()) return failed(__LINE__);
    project = session->arrangement();
    if (project.midiClips.size() != 1 || *project.midiClips.front().pattern != phrase) return failed(__LINE__);
    const auto exported = folder.getChildFile("Pattern.mid");
    MidiPattern imported;
    if (session->exportMidi(exported, clip, {}).isNotEmpty() || Session::readMidiLoop(exported, imported).isNotEmpty() ||
        imported.notes.size() != phrase.notes.size()) return failed(__LINE__);
    for (size_t i = 0; i < phrase.notes.size(); ++i)
    {
        const auto& before = phrase.notes[i];
        const auto& after = imported.notes[i];
        if (before.key != after.key || before.velocity != after.velocity ||
            !near(before.beat, after.beat) || !near(before.length, after.length)) return failed(__LINE__);
    }
    return true;
}

bool melodySeeds()
{
    const TempoMap map{120, {}, {}};
    const studio::MidiProcessorTime time{0.05, 0.1, {}, &map};
    MidiProcessorSettings rack;
    rack.slots.push_back({juce::Uuid{}, studio::melody::type, "1", false});
    rack.slots.push_back({juce::Uuid{}, MidiProcessorSlot::quantize, "1/8", false});
    std::array<std::array<int, 4>, studio::melody::seedCount> pitches{};
    for (int seed = 0; seed < studio::melody::seedCount; ++seed)
    {
        rack.slots.front().state = juce::String(seed + 1);
        const auto* generator = studio::melody::active(rack);
        if (!generator) return false;
        const auto phrase = studio::melody::generate(rack, *generator, time, {16, 127, 99});
        auto& row = pitches[static_cast<size_t>(seed)];
        for (size_t i = 0; i < phrase.size(); ++i)
        {
            const auto& [voice, length] = phrase[i];
            if (voice.channel != 16 || voice.velocity != 99 || !juce::isPositiveAndBelow(voice.key, 128) ||
                !near(voice.delay, i < 2 ? .2 : .45) || !near(length, .09375)) return false;
            row[i] = voice.key;
        }
        if (row[0] != 127 || std::find(pitches.begin(), pitches.begin() + seed, row) != pitches.begin() + seed)
            return false;
    }
    rack.slots.front().bypassed = true;
    return studio::melody::active(rack) == nullptr;
}

int melodyTake(const juce::File& root, MidiProcessorSettings::Tap tap)
{
    auto session = std::make_unique<Session>();
    session->setTempo(120);
    if (session->addTrack("Seeded melody", true) != 0) return 3080;
    auto track = session->arrangement().tracks.front();
    track.midiInput = "Melody input";
    track.midiProcessors.tap = tap;
    track.midiProcessors.slots = {{juce::Uuid{}, MidiProcessorSlot::quantize, "1/16", false},
                                  {juce::Uuid{}, studio::melody::type, "3", false}};
    if (!session->setTrackSettings(0, track)) return 3081;
    session->setMidiMonitorTracks({track.id}, track.id);
    if (session->record({RecordRoute{0, 0, {}, true}}, 0).isNotEmpty()) return 3082;
    juce::AudioBuffer<float> block(2, 480);
    const auto advance = [&](int count) { while (count-- > 0) tick(*session, block, 480); };
    advance(5);
    session->receiveMidi(track.midiInput, juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)));
    advance(3);
    session->receiveMidi(track.midiInput, juce::MidiMessage::noteOff(1, 60));
    advance(92);
    std::vector<int> recorded;
    if (session->finishRecording(recorded).isNotEmpty()) return 3083;
    const auto printed = tap == MidiProcessorSettings::Tap::processed;
    const auto folder = root.getChildFile(printed ? "Printed melody" : "Raw melody");
    const auto saved = folder.getChildFile("Project.udaw");
    if (session->saveProject(saved).isNotEmpty()) return 3084;
    session = std::make_unique<Session>();
    if (session->openProject(saved).isNotEmpty()) return 3085;
    const auto project = session->arrangement();
    if (project.midiClips.size() != 1 || project.tracks.front().midiProcessors != track.midiProcessors) return 3086;
    const auto& clip = project.midiClips.front();
    const auto& notes = clip.pattern->notes;
    if (notes.size() != (printed ? 4u : 1u)) return 3087;
    const auto timing = project.timing();
    const auto reference = studio::melody::generate(track.midiProcessors, track.midiProcessors.slots.back(),
        {0.05, 0.1, {}, &timing}, {1, 60, 100});
    for (size_t i = 0; i < notes.size(); ++i)
        if (notes[i].processed != printed || notes[i].key != reference[i].voice.key ||
            !near(notes[i].beat, printed ? (i + 1) * 0.25 : 0.1) ||
            !near(notes[i].length, printed ? 0.1875 : 0.06)) return 3088;

    const auto file = folder.getChildFile("Phrase.mid");
    if (session->exportMidi(file, {}, track.id).isNotEmpty()) return 3089;
    const auto input = file.createInputStream();
    juce::MidiFile midi;
    if (!input || !midi.readFrom(*input) || midi.getNumTracks() != 2) return 3090;
    size_t n = 0;
    for (const auto* event : *midi.getTrack(1))
    {
        const auto& msg = event->message;
        if (!msg.isNoteOnOrOff()) continue;
        if (n >= 8 || msg.isNoteOn() != (n % 2 == 0) || msg.getNoteNumber() != reference[n / 2].voice.key ||
            !near(msg.getTimeStamp(), (n / 2 + 1) * 240 + (n % 2) * 180)) return 3091;
        ++n;
    }
    if (n != 8) return 3092;
    InstrumentBounce bounce;
    if (session->prepareInstrumentBounce(track.id, false, bounce).isNotEmpty()) return 3093;
    bounce.render();
    if (!bounce.source || bounce.source->samples.getNumSamples() < 26000 ||
        bounce.source->samples.getMagnitude(0, 0, 5999) > 0.00001f ||
        bounce.source->samples.getMagnitude(0, 24000, 1000) < 0.001f) return 3094;
    session->seek(0.52);
    session->togglePlayback();
    advance(2);
    if (block.getMagnitude(0, 0, 480) < 0.001f) return 3095;
    session->stop();
    session->seek(0);
    session->setRange({0, 0.75});
    session->setLoopEnabled(true);
    session->togglePlayback();
    for (int pass = 0; pass < 2; ++pass)
    {
        advance(10);
        if (block.getMagnitude(0, 0, 480) > 0.00001f) return 3096;
        advance(5);
        if (block.getMagnitude(0, 0, 480) < 0.001f) return 3097;
        advance(60);
    }
    session->stop();
    return 0;
}

bool releasesLiveInput()
{
    auto session = std::make_unique<Session>();
    session->setTempo(120);
    if (session->addTrack("First instrument", true) != 0 || session->addTrack("Second instrument", true) != 1) return false;
    const auto tracks = session->arrangement().tracks;
    auto first = tracks[0];
    const auto second = tracks[1].id;
    first.midiInput = "Test input";
    first.midiProcessors = settingsFor(MidiProcessorSettings::Tap::raw);
    if (!session->setTrackSettings(0, first)) return false;
    const auto note = juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100));
    juce::AudioBuffer<float> block(2, 512);
    const auto peak = [&](int frames) { tick(*session, block, frames); return block.getMagnitude(0, 0, frames); };
    session->setMidiMonitorTracks({first.id}, first.id);
    session->receiveMidi(first.midiInput, note);
    if (peak(120) > 0.00001f) return false;
    session->setMidiMonitorTracks({second}, second);
    if (peak(512) > 0.00001f) return false;
    session->setMidiMonitorTracks({first.id}, first.id);
    session->receiveMidiForTrack(first.id, note);
    if (peak(256) > 0.00001f || peak(512) < 0.001f) return false;
    session->seek(0.15);
    if (peak(512) > 0.00001f) return false;
    session->receiveMidiForTrack(first.id, note);
    if (peak(512) < 0.001f) return false;
    first.midiProcessors.slots.back().bypassed = true;
    if (!session->setTrackSettings(0, first) || peak(512) > 0.00001f) return false;
    session->receiveMidiForTrack(first.id, note);
    if (peak(120) < 0.001f) return false;
    session->stop();
    return peak(512) < 0.00001f;
}

bool loopsAndPauses()
{
    auto session = std::make_unique<Session>();
    session->setTempo(120);
    if (session->addTrack("Looped instrument", true) != 0) return false;
    auto track = session->arrangement().tracks.front();
    track.midiProcessors = settingsFor(MidiProcessorSettings::Tap::raw);
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0, 0.25, 60}};
    pattern->controls = {{0, 0xb0, 74, 96}};
    if (!session->setTrackSettings(0, track) ||
        !session->putMidiClip({juce::Uuid{}, track.id, "Note across loop", 0, 4, pattern})) return false;
    session->setRange({0, 0.02});
    session->setLoopEnabled(true);
    session->togglePlayback();
    juce::AudioBuffer<float> block(2, 480);
    for (int pass = 0; pass < 3; ++pass)
    {
        tick(*session, block, 480);
        if (block.getMagnitude(0, 0, 480) > 0.00001f) return false;
        tick(*session, block, 480);
        if (block.getMagnitude(0, 0, 480) < 0.001f) return false;
    }
    session->receiveMidiForTrack(track.id, juce::MidiMessage::noteOn(1, 64, static_cast<juce::uint8>(100)));
    session->togglePlayback();
    tick(*session, block, 480);
    return !session->isPlaying() && block.getMagnitude(0, 0, 480) < 0.00001f;
}
}

int exerciseMidiProcessorChain(const juce::File& root)
{
    if (!routesHeldNotes()) return 3040;
    if (!quantizeGrid()) return 3073;
    if (!melodySeeds()) return 3074;
    if (!randomizerWorkflow(root)) return 3099;
    if (!cleanupWorkflow(root)) return 3100;
    for (const auto tap : {MidiProcessorSettings::Tap::raw, MidiProcessorSettings::Tap::processed})
        if (const auto result = melodyTake(root, tap); result != 0)
        {
            std::fprintf(stderr, "Seeded melody tap %d failed at %d\n", static_cast<int>(tap), result);
            return result;
        }
    for (const auto tap : {MidiProcessorSettings::Tap::raw, MidiProcessorSettings::Tap::processed})
        if (const auto result = quantizedTake(root, tap); result != 0)
        {
            std::fprintf(stderr, "Live quantize tap %d failed at %d\n", static_cast<int>(tap), result);
            return result;
        }
    for (const auto tap : {MidiProcessorSettings::Tap::raw, MidiProcessorSettings::Tap::processed})
        if (const auto result = exerciseTap(root, tap); result != 0)
        {
            std::fprintf(stderr, "MIDI record tap %d failed at %d\n", static_cast<int>(tap), result);
            return result;
        }
    if (!releasesLiveInput())
    {
        std::fputs("MIDI live release test failed.\n", stderr);
        return 3056;
    }
    return loopsAndPauses() ? 0 : 3057;
}
}
