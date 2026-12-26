#include "WorkflowCases.h"
#include "../../Bounce.h"
#include "../../Project/ProjectInternal.h"

namespace workflow_tests
{
namespace
{
bool checkCycleOrder()
{
    DrumSteps design;
    design.rows[1][0] = {96, 2, 65};
    const auto legacy = patternFromSteps(design);
    if (legacy.notes != std::vector<MidiNote>{{0, 0.09375, 38, 96, 10, 65, 33},
                                             {0.125, 0.09375, 38, 96, 10, 65, 33}}) return false;
    auto stored = udaw::project::encodeDrumSteps(design);
    if (stored.getDynamicObject()->hasProperty("lanes")) return false;
    const auto restored = udaw::project::decodeDrumSteps(stored);
    if (!restored || *restored != design || patternFromSteps(*restored) != legacy) return false;
    design.columns = DrumSteps::maximum;
    design.rows[1][127] = {90, 4, 65, 100, 49};
    const auto longPattern = patternFromSteps(design);
    if (!longPattern.valid() || longPattern.notes.front().chanceGroup != 33 ||
        longPattern.notes.back().chanceGroup <= 256 || longPattern.notes.back().beat >= design.beats) return false;
    design.lanes[0] = {5, 1, DrumLane::reverse};
    design.lanes[1] = {3, 1, DrumLane::pingPong};
    constexpr std::array reversed {3, 2, 1, 0, 4, 3};
    constexpr std::array reflected {1, 2, 1, 0, 1, 2};
    for (int i = 0; i < 6; ++i)
        if (design.columnAt(0, i) != reversed[static_cast<size_t>(i)] ||
            design.columnAt(1, i) != reflected[static_cast<size_t>(i)]) return false;
    stored = udaw::project::encodeDrumSteps(design);
    const auto reread = udaw::project::decodeDrumSteps(stored);
    if (!reread || *reread != design) return false;
    stored.getDynamicObject()->setProperty("columns", 129);
    if (udaw::project::decodeDrumSteps(stored)) return false;
    design.rows[1][0].gate = 101;
    return !design.valid();
}

bool checkPlayedNotes(Session& session, const juce::Uuid& track, const juce::Uuid& clip,
                      const MidiPattern& expected, const juce::File& folder)
{
    const auto file = folder.getChildFile("Steps.mid");
    if (session.exportMidi(file, clip).isNotEmpty()) return false;
    auto input = file.createInputStream();
    juce::MidiFile midi;
    if (!input || !midi.readFrom(*input) || midi.getTimeFormat() != 960) return false;
    std::vector<std::array<int, 3>> found, wanted;
    for (int i = 0; i < midi.getNumTracks(); ++i)
        for (const auto* event : *midi.getTrack(i))
            if (event->message.isNoteOn() && event->noteOffObject)
                found.push_back({event->message.getNoteNumber(), juce::roundToInt(event->message.getTimeStamp()),
                                 juce::roundToInt(event->noteOffObject->message.getTimeStamp())});
    for (const auto& note : expected.notes)
        wanted.push_back({note.key, juce::roundToInt(note.beat * 960), juce::roundToInt((note.beat + note.length) * 960)});
    std::sort(found.begin(), found.end());
    std::sort(wanted.begin(), wanted.end());
    if (found != wanted) return false;

    // The first kick is shifted +25% of a sixteenth (1,500 frames at 120 BPM).
    InstrumentBounce bounce;
    if (session.prepareInstrumentBounce(track, false, bounce).isNotEmpty()) return false;
    bounce.render();
    const auto timed = [](const juce::AudioBuffer<float>& audio) {
        return audio.getNumSamples() >= 2048 && audio.getMagnitude(0, 0, 1499) < 1.e-5f &&
               audio.getMagnitude(0, 1500, 548) > 1.e-3f;
    };
    if (!bounce.source || !timed(bounce.source->samples)) return false;
    session.seek(0);
    session.togglePlayback();
    juce::AudioBuffer<float> output(2, 2048), block(2, 256);
    for (int i = 0; i < 2048; i += 256)
    {
        tick(session, block, 256);
        output.copyFrom(0, i, block, 0, 0, 256);
    }
    session.stop();
    return timed(output);
}
}

int exerciseDrumCycles(const juce::File& root)
{
    const auto fail = [](const char* reason) { std::fprintf(stderr, "Drum cycle: %s\n", reason); return 3180; };
    if (!checkCycleOrder()) return fail("legacy, order, boundary or persistence");
    DrumSteps design;
    design.lanes[0].count = 5;
    design.lanes[1].count = 7;
    design.rows[0][0] = {104, 2, 100, 50, 25};
    design.rows[1][2] = {91, 1, 100, 80, -10};
    const auto phrase = patternFromSteps(design);
    if (!phrase.valid() || phrase.notes.size() != 10) return fail("partial cycles");
    int kick = 0, snare = 0;
    for (const auto& note : phrase.notes)
    {
        if (note.key == drumNotes[0])
        {
            if (note.chanceGroup != 1 || !near(note.beat, 0.0625 + (kick / 2) * 1.25 + (kick % 2) * 0.125) ||
                !near(note.length, 0.0625)) return fail("kick repeats, gate or shift");
            ++kick;
        }
        else if (note.key == drumNotes[1])
        {
            if (note.chanceGroup != 35 || !near(note.beat, 0.475 + snare * 1.75) ||
                !near(note.length, 0.2)) return fail("snare gate or shift");
            ++snare;
        }
    }
    if (kick != 8 || snare != 2) return fail("5 and 7 step lanes");
    auto session = std::make_unique<Session>();
    session->setTempo(120);
    juce::Uuid id;
    if (!session->placeLoopPattern("Cycles", phrase, 0, {}, true, session->revision(), id, design))
        return fail("insert");
    const auto linked = session->duplicateLinkedMidiClip(id);
    if (!linked) return fail("linked duplicate");
    const auto folder = root.getChildFile("Step cycles");
    const auto project = folder.getChildFile("Cycles.udaw");
    if (session->saveProject(project).isNotEmpty()) return fail("save");
    session = std::make_unique<Session>();
    if (session->openProject(project).isNotEmpty()) return fail("reopen");
    const auto clips = session->arrangement().midiClips;
    if (clips.size() != 2 || clips[0].pattern != clips[1].pattern || !clips[0].steps ||
        clips[0].steps != clips[1].steps || *clips[0].steps != design ||
        !checkPlayedNotes(*session, clips[0].track, id, phrase, folder)) return fail("reloaded MIDI, bounce or live timing");
    auto edit = clips[1];
    design.lanes[0] = {5, 3, DrumLane::pingPong};
    edit.steps = std::make_shared<const DrumSteps>(design);
    edit.pattern = std::make_shared<const MidiPattern>(patternFromSteps(design));
    if (!session->setClipEditLocks({}, {id}, EditLock::all) || session->putMidiClip(edit) ||
        !session->setClipEditLocks({}, {id}, EditLock::none) || !session->putMidiClip(edit) ||
        session->arrangement().midiClips.front().steps != edit.steps ||
        !session->undo() || session->arrangement().midiClips != clips || !session->redo())
        return fail("linked edit, lock or history");
    edit.steps.reset();
    if (!session->putMidiClip(edit)) return fail("convert");
    const auto converted = session->arrangement().midiClips;
    if (converted[0].steps || converted[1].steps || converted[0].pattern != edit.pattern ||
        converted[1].pattern != edit.pattern || !session->undo() || !session->makeMidiPatternIndependent(*linked) ||
        !session->arrangement().midiClips[1].patternLink.isNull()) return fail("conversion or unlink");
    return 0;
}
}
