#include "WorkflowCases.h"
#include "../../Session.h"
#include "../../Mixer.h"
#include <cmath>

namespace workflow_tests
{
int exerciseOverrideTrack(const juce::File& root)
{
    Session studio;
    if (!studio.splitOverrideSection(3) || !studio.splitOverrideSection(5)) return 443;
    TempoChange bridge {3, 90, {7, 8}};
    auto& fx = bridge.overrides;
    fx.endBpm = 150;
    fx.key = {4, 3};
    fx.swing = 66;
    fx.clickSubdivision = 2;
    fx.clickAccents = 1 | (1 << 2) | (1 << 4);
    if (!studio.setTempoChange(3, bridge)) return 444;
    const auto project = studio.arrangement();
    const auto map = project.timing();
    const auto finish = 4 + 7 * std::log(150.0 / 90);
    if (!near(map.timeAtBar(3), 4) || !near(map.timeAtBar(5), finish) ||
        !near(map.barAtTime(map.timeAtBar(4.5)), 4.5) ||
        !near(map.bpmAtTime(map.timeAtBar(4)), 120) ||
        !near(map.swingQuarter(8.5), 8.66) ||
        !near(map.midiQuarterAtTime(map.midiTimeAtQuarter(8.5)), 8.5) ||
        !near(map.swingQuarter(11.25), 11.25) || map.atBar(5).bpm != 120 || map.atBar(5).meter != TimeSignature{} ||
        !map.atBar(3).overrides.key.contains(4) || map.atBar(3).overrides.key.contains(5))
        return 445;
    int pulses = 0, accents = 0;
    double previous = 0;
    map.eachClick(map.timeAtBar(3), map.timeAtBar(4), [&](double at, int, int beat, int subdiv, const TempoMap::Section& point) {
        if (at <= previous) pulses = -100;
        if (subdiv == 0 && (point.overrides.clickAccents & (1 << beat)) != 0) ++accents;
        previous = at;
        ++pulses;
    });
    if (pulses != 14 || accents != 3 || !studio.splitOverrideSection(4)) return 446;
    const auto split = studio.arrangement();
    if (!near(split.timing().timeAtBar(5), finish) || !near(split.timing().bpmAtTime(split.timing().timeAtBar(4)), 120) ||
        split.tempoChanges[1].overrides != (SectionOverrides{.endBpm = 150, .key = {4, 3}, .swing = 66,
          .clickSubdivision = 2, .clickAccents = 21}) ||
        !studio.undo() || studio.arrangement().tempoChanges != project.tempoChanges || !studio.redo())
        return 447;
    const auto path = root.getChildFile("Overrides").getChildFile("Project.udaw");
    Session restored;
    if (studio.saveProject(path, true, ProjectView{.showOverrides = true}).isNotEmpty() ||
        restored.openProject(path).isNotEmpty() || restored.arrangement().tempoChanges != split.tempoChanges)
        return 448;
    return 0;
}

int exerciseMidiEdgeCases(const juce::File& root)
{
    Session studio;
    studio.setTempo(120);
    if (studio.addTrack({}, true) != 0)
        return 610;
    const auto track = studio.arrangement().tracks.front().id;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0, 1, 60, 100, 1}};
    MidiClip clip{juce::Uuid{}, track, "MIDI edge cases", 0, 4.000625, pattern};
    if (!studio.putMidiClip(clip) || !studio.separateMidiRepeats(clip.id))
        return 611;
    const auto project = root.getChildFile("Short MIDI tail.mydaw");
    Session reopened;
    if (studio.saveProject(project).isNotEmpty() || reopened.openProject(project).isNotEmpty())
        return 612;
    const auto parts = reopened.arrangement().midiClips;
    if (parts.size() != 2 || !near(parts.back().length, 0.000625, 1e-9))
        return 613;

    const auto file = root.getChildFile("Pattern trailing rest.mid");
    Session imported;
    if (studio.exportMidi(file, clip.id).isNotEmpty() || imported.importMidi(file, 0).isNotEmpty() ||
        !near(imported.arrangement().midiClips.front().length, 4))
        return 614;

    pattern = std::make_shared<MidiPattern>();
    pattern->controls = {{0.25, 0xe1, 3, 65}};
    clip.pattern = pattern;
    clip.length = 4;
    const auto wheel = root.getChildFile("Pitch wheel only.mid");
    Session controllers;
    if (!studio.putMidiClip(clip) || studio.exportMidi(wheel, clip.id).isNotEmpty() ||
        controllers.importMidi(wheel, 0).isNotEmpty())
        return 615;
    const auto controllerParts = controllers.arrangement().midiClips;
    if (controllerParts.size() != 1 || !controllerParts.front().pattern->notes.empty() ||
        controllerParts.front().pattern->controls != pattern->controls)
        return 616;

    pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0, 1, 60, 100, 3}};
    pattern->controls = {{0.25, 0xb2, 64, 127}};
    clip.pattern = pattern;
    clip.length = 6;
    const auto pedal = root.getChildFile("Sustain releases.mid");
    if (!studio.putMidiClip(clip) || studio.exportMidi(pedal, clip.id).isNotEmpty())
        return 617;
    juce::MidiFile decoded;
    auto stream = pedal.createInputStream();
    if (!stream || !decoded.readFrom(*stream) || decoded.getNumTracks() != 2)
        return 618;
    std::vector<double> releases;
    for (const auto* event : *decoded.getTrack(1))
        if (event->message.isSustainPedalOff() && event->message.getChannel() == 3)
            releases.push_back(event->message.getTimeStamp());
    Session pedalImport;
    if (releases != std::vector{3840.0, 5760.0} || pedalImport.importMidi(pedal, 0).isNotEmpty() ||
        !near(pedalImport.arrangement().midiClips.front().length, 6))
        return 619;

    const auto dense = root.getChildFile("Too many notes.mid");
    {
        juce::MidiFile fixture;
        fixture.setTicksPerQuarterNote(960);
        juce::MidiMessageSequence sequence;
        for (size_t i = 0; i <= MidiPattern::maxEvents; ++i)
        {
            sequence.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), i * 120.0);
            sequence.addEvent(juce::MidiMessage::noteOff(1, 60), i * 120.0 + 60);
        }
        fixture.addTrack(sequence);
        auto output = dense.createOutputStream();
        if (!output || !fixture.writeTo(*output, 0))
            return 620;
    }
    Session denseImport;
    denseImport.setTempo(120);
    if (denseImport.importMidi(dense, 0) != "The MIDI file exceeds the supported pattern length or event limits." ||
        !denseImport.arrangement().midiClips.empty())
        return 621;
    return 0;
}

int exerciseMidiTrackTrailingRests(const juce::File& root)
{
    Session studio;
    studio.setTempo(120);
    if (studio.addTrack({}, true) != 0)
        return 637;
    const auto id = studio.arrangement().tracks.front().id;
    auto notes = std::make_shared<MidiPattern>();
    notes->notes = {{0, 1, 60, 100, 1}};
    const auto blank = std::make_shared<MidiPattern>();
    if (!studio.putMidiClip({juce::Uuid{}, id, "Note", 0, 4, notes}) ||
        !studio.putMidiClip({juce::Uuid{}, id, "Trailing rest", 4, 4, blank}) ||
        !studio.putMidiClip({juce::Uuid{}, id, "Muted", 8, 4, notes, true}) ||
        !studio.setTempoChange(30, TempoChange{30, 90, {3, 4}}))
        return 638;
    for (const auto selectedTrack : {std::optional<juce::Uuid>{}, std::optional{id}})
    {
        const auto path = root.getChildFile(selectedTrack ? "Track trailing rests.mid" : "Project trailing rests.mid");
        Session imported;
        if (studio.exportMidi(path, {}, selectedTrack).isNotEmpty() || imported.importMidi(path, 0).isNotEmpty())
            return 639;
        auto input = path.createInputStream();
        juce::MidiFile midi;
        if (!input || !midi.readFrom(*input) || midi.getLastTimestamp() != 8 * midi.getTimeFormat()) return 639;
        const auto parts = imported.arrangement().midiClips;
        if (parts.size() != 1 || !near(parts.front().length, 8) || parts.front().pattern->notes != notes->notes)
            return 640;
    }
    return 0;
}

int exerciseMidiSwingExport(const juce::File& root)
{
    auto studio = std::make_unique<Session>();
    auto section = TempoChange::inherited(1);
    section.overrides.swing = 75;
    studio->setTempo(120);
    if (studio->addTrack({}, true) != 0 || !studio->setTempoChange(1, section)) return 1405;
    const auto track = studio->arrangement().tracks.front().id;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0.25, 0.25, 60, 100, 1}};
    pattern->controls = {{0.125, 0xb0, 1, 65}};
    MidiClip clip {juce::Uuid(), track, "Swing", 0.25, 1, pattern};
    if (!studio->putMidiClip(clip)) return 1405;
    const auto file = root.getChildFile("Swing.mid");
    const auto check = [&](std::optional<juce::Uuid> selected, TimeRange range,
                           int control, int on, int off, int end) {
        if (studio->exportMidi(file, selected, track, range).isNotEmpty()) return false;
        auto input = file.createInputStream();
        juce::MidiFile decoded;
        if (!input || !decoded.readFrom(*input) || decoded.getNumTracks() != 2 || decoded.getLastTimestamp() != end)
            return false;
        bool foundControl = false, foundOn = false, foundOff = false;
        for (const auto* event : *decoded.getTrack(1))
        {
            const auto& message = event->message;
            if (message.isControllerOfType(1)) foundControl |= message.getTimeStamp() == control;
            if (message.isNoteOn()) foundOn |= message.getTimeStamp() == on;
            if (message.isNoteOff()) foundOff |= message.getTimeStamp() == off;
        }
        return foundControl && foundOn && foundOff;
    };
    return check({}, {}, 540, 720, 840, 1320) && check(clip.id, {}, 180, 360, 480, 960) &&
           check({}, {0.25, 0.4375}, 60, 240, 360, 360) ? 0 : 1406;
}

int exerciseAdjoiningMidiPedals(const juce::File& root)
{
    Session studio;
    studio.setTempo(120);
    if (studio.addTrack({}, true) != 0)
        return 641;
    const auto id = studio.arrangement().tracks.front().id;
    auto first = std::make_shared<MidiPattern>();
    first->notes = {{0, 4, 60, 100, 1}};
    first->controls = {{0, 0xb0, 64, 127}};
    auto second = std::make_shared<MidiPattern>();
    second->notes = {{0, 0.25, 67, 100, 1}};
    second->controls = {{0, 0xb0, 64, 127}, {0, 0xb0, 64, 0}, {0, 0xb0, 64, 96}};
    const juce::Uuid firstId;
    if (!studio.putMidiClip({juce::Uuid{}, id, "Second", 4, 4, second}) ||
        !studio.putMidiClip({firstId, id, "First", 0, 4, first}))
        return 642;

    const auto path = root.getChildFile("Adjoining pedal changes.mid");
    bool exportedInOrder = false;
    if (studio.exportMidi(path).isEmpty())
    {
        auto input = path.createInputStream();
        juce::MidiFile midi;
        if (input && midi.readFrom(*input) && midi.getNumTracks() == 2)
        {
            std::vector<int> pedal;
            for (const auto* event : *midi.getTrack(1))
            {
                const auto& message = event->message;
                if (message.isControllerOfType(64) && message.getTimeStamp() == 3840)
                    pedal.push_back(message.getControllerValue());
            }
            exportedInOrder = pedal == std::vector{0, 127, 0, 96};
        }
    }

    const auto project = studio.arrangement();
    Mixer mixer(rate, project.tracks.size());
    const int length = static_cast<int>(rate * 3);
    juce::AudioBuffer<float> output(2, length);
    mixer.render(project, output.getArrayOfWritePointers(), 2, length, 0);
    const auto sustained = output.getMagnitude(0, static_cast<int>(rate * 2.75), static_cast<int>(rate * 0.25));
    if (!exportedInOrder)
        return sustained < 0.05f ? 643 : 644;
    if (sustained < 0.05f || !studio.joinNextMidiClip(firstId))
        return 645;
    const auto joined = studio.arrangement();
    Mixer joinedMixer(rate, joined.tracks.size());
    juce::AudioBuffer<float> joinedOutput(2, length);
    joinedMixer.render(joined, joinedOutput.getArrayOfWritePointers(), 2, length, 0);
    joinedOutput.addFrom(0, 0, output, 0, 0, length, -1);
    return near(joinedOutput.getMagnitude(0, 0, length), 0) ? 0 : 712;
}

int exerciseMusicEdits(const juce::File& root)
{
    {
        Session studio;
        const auto row = studio.addSynthTrack(0);
        if (!studio.editAutomation(row, AutomationParameter::gain, 4.5, 0.1f, -1, true))
            return 713;
        studio.setMarker({"Verse", 2, 4});
        studio.setMarker({"Chorus", 4, 6});
        const auto peak = [](const Arrangement& project) {
            Mixer mixer(rate, project.tracks.size(), false);
            juce::AudioBuffer<float> output(2, 256);
            mixer.render(project, output.getArrayOfWritePointers(), 2, 256, 128);
            return output.getMagnitude(0, 256);
        };
        const auto before = peak(studio.arrangement());
        if (before <= 0 || studio.reorderSection(1, 0).isNotEmpty() || !near(before, peak(studio.arrangement())))
            return 714;
    }
    {
        Session studio;
        studio.addTrack({}, true);
        const auto track = studio.arrangement().tracks.front().id;
        const juce::Uuid firstId;
        auto first = std::make_shared<MidiPattern>();
        first->notes = {{0, 0.5, 60, 100, 1}};
        first->controls = {{0, 0xb0, 64, 127}};
        auto next = std::make_shared<MidiPattern>();
        next->notes = {{0, 0.5, 67, 100, 1}};
        if (!studio.putMidiClip({firstId, track, "Pedal", 0, 4, first}) ||
            !studio.putMidiClip({juce::Uuid{}, track, "After gap", 8, 4, next}) || !studio.joinNextMidiClip(firstId))
            return 715;
        const auto path = root.getChildFile("Joined pedal gap.mid");
        if (studio.exportMidi(path).isNotEmpty())
            return 716;
        auto stream = path.createInputStream();
        juce::MidiFile midi;
        if (!stream || !midi.readFrom(*stream) || midi.getNumTracks() != 2)
            return 717;
        std::vector<double> releases;
        for (const auto* event : *midi.getTrack(1))
            if (event->message.isSustainPedalOff())
                releases.push_back(event->message.getTimeStamp() / midi.getTimeFormat());
        if (releases != std::vector{4.0})
            return 718;
    }
    {
        Session studio;
        studio.addTrack({}, true, false, true);
        const auto track = studio.arrangement().tracks.front().id;
        const juce::Uuid id;
        DrumSteps design;
        design.rows[0][0] = {100, 1, 50};
        auto pattern = std::make_shared<const MidiPattern>(patternFromSteps(design));
        const auto hits = [&](const Arrangement& project) {
            std::vector<double> beats;
            for (const auto& clip : project.midiClips)
            {
                juce::MidiMessageSequence messages;
                clip.pattern->addMessages(messages, [&](double offset) { return 960 * (clip.beat + offset); },
                                          clip.length, {}, clip.chanceRepeatOffset);
                for (const auto* event : messages)
                    if (event->message.isNoteOn())
                        beats.push_back(event->message.getTimeStamp() / 960);
            }
            return beats;
        };
        if (!studio.putMidiClip({id, track, "Drum repeats", 0, 32, pattern, false, 0, {},
                                 std::make_shared<const DrumSteps>(design)}))
            return 719;
        const auto before = hits(studio.arrangement());
        if (before.empty() || before.size() == 8 || !studio.separateMidiRepeats(id) || hits(studio.arrangement()) != before)
            return 720;
        const auto path = root.getChildFile("Independent repeats").getChildFile("Project.udaw");
        Session reopened;
        if (studio.saveProject(path).isNotEmpty() || reopened.openProject(path).isNotEmpty() ||
            hits(reopened.arrangement()) != before || !reopened.undo() || reopened.arrangement().midiClips.size() != 1 ||
            hits(reopened.arrangement()) != before)
            return 721;
    }
    return 0;
}

int exerciseAdjacentMidiNotesWireOrder(const juce::File& root)
{
    Session studio;
    if (studio.addTrack({}, true) != 0)
        return 646;
    const auto id = studio.arrangement().tracks.front().id;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{1, 1, 60, 100, 1}, {0, 1, 60, 101, 1}, {3, MidiPattern::minimumLength, 62, 103, 1}};
    pattern->controls = {{1, 0xb0, 1, 33}, {1, 0xb0, 1, 97}};
    if (!studio.putMidiClip({juce::Uuid{}, id, "Reverse entry", 0, 4, pattern}))
        return 647;
    const auto path = root.getChildFile("Adjacent notes wire order.mid");
    juce::MemoryBlock wire;
    if (studio.exportMidi(path).isNotEmpty() || !path.loadFileAsData(wire))
        return 648;
    const auto* begin = static_cast<const juce::uint8*>(wire.getData());
    const auto* end = begin + wire.getSize();
    // One quarter's delta (960 ticks), outgoing note off, incoming note on, then the two controls.
    // The second control uses running status. Reading via MidiFile would reorder the note events.
    constexpr std::array<juce::uint8, 16> seam{
        0x87, 0x40, 0x80, 60, 0, 0, 0x90, 60, 100, 0, 0xb0, 1, 33, 0, 1, 97};
    if (std::search(begin, end, seam.begin(), seam.end()) == end)
        return 649;
    constexpr std::array<juce::uint8, 7> minimumNote{0x90, 62, 103, 1, 0x80, 62, 0};
    return std::search(begin, end, minimumNote.begin(), minimumNote.end()) != end ? 0 : 650;
}

int exerciseOverlappingMidiNotesWireOrder(const juce::File& root)
{
    for (const bool fractional : {false, true})
    {
        Session studio;
        if (studio.addTrack({}, true) != 0)
            return 651;
        const auto track = studio.arrangement().tracks.front().id;
        auto incoming = std::make_shared<MidiPattern>();
        incoming->beats = 8;
        incoming->notes = {{fractional ? 4.0004 : 4, 1, 60, 100, 1}};
        auto outgoing = std::make_shared<MidiPattern>();
        outgoing->notes = {{1, fractional ? 1.00045 : 1, 60, 101, 1}};
        auto tiny = std::make_shared<MidiPattern>();
        tiny->notes = {{0, MidiPattern::minimumLength, 63, 102, 1}};
        if (!studio.putMidiClip({juce::Uuid{}, track, "Incoming note in earlier clip", 0, 8, incoming}) ||
            !studio.putMidiClip({juce::Uuid{}, track, "Outgoing note in later clip", 2, 4, outgoing}) ||
            !studio.putMidiClip({juce::Uuid{}, track, "Short tail", 8, 0.0004, tiny}))
            return 652;
        const auto path = root.getChildFile(fractional ? "Fractional overlap.mid" : "Exact overlap.mid");
        juce::MemoryBlock wire;
        if (studio.exportMidi(path, {}, track).isNotEmpty() || !path.loadFileAsData(wire))
            return 653;
        const auto* begin = static_cast<const juce::uint8*>(wire.getData());
        const auto* end = begin + wire.getSize();
        constexpr std::array<juce::uint8, 9> seam{0x87, 0x40, 0x80, 60, 0, 0, 0x90, 60, 100};
        if (std::search(begin, end, seam.begin(), seam.end()) == end)
            return fractional ? 655 : 654;
        constexpr std::array<juce::uint8, 11> tail{0x90, 63, 102, 1, 0x80, 63, 0, 0, 0xff, 0x2f, 0};
        if (std::search(begin, end, tail.begin(), tail.end()) == end)
            return 656;
    }
    return 0;
}
}
