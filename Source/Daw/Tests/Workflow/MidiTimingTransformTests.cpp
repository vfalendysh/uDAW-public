#include "WorkflowCases.h"
#include "../../MidiNoteEdits.h"

namespace workflow_tests
{
int exerciseMidiTimingTransforms(const juce::File& root)
{
    using studio::MidiStrum;
    MidiPattern chord;
    chord.notes = {{0.25, 0.5, 72, 91, 1}, {0.25, 0.5, 65, 94, 2}, {0.25, 0.5, 60, 97, 1},
                   {0.25, 0.5, 67, 103, 1}, {0.25, 0.5, 63, 90, 1}, {1, 0.125, 62, 101, 1}};
    chord.controls = {{0.125, 0xb0, 1, 42}};
    const std::set<int> voices{0, 1, 2, 3, 5};
    auto rising = chord;
    studio::strumMidiNotes(rising, voices, {.spread = 0.25, .curve = 0.5, .ends = MidiStrum::Ends::fixed});
    if (!rising.valid() || rising.notes[2] != chord.notes[2] || rising.notes[1] != chord.notes[1] ||
        rising.notes[4] != chord.notes[4] || rising.notes[5] != chord.notes[5] || rising.controls != chord.controls ||
        !near(rising.notes[3].beat, 0.3125) || !near(rising.notes[0].beat, 0.5) ||
        !near(rising.notes[3].beat + rising.notes[3].length, 0.75) ||
        !near(rising.notes[0].beat + rising.notes[0].length, 0.75))
        return 2990;

    auto falling = chord;
    studio::strumMidiNotes(falling, voices, {MidiStrum::Direction::highToLow, 0.25, -0.5, MidiStrum::Ends::move});
    if (!falling.valid() || falling.notes[0] != chord.notes[0] || !near(falling.notes[3].beat, 0.4375) ||
        !near(falling.notes[2].beat, 0.5) || falling.notes[2].length != chord.notes[2].length ||
        falling.notes[3].length != chord.notes[3].length)
        return 2991;
    auto tight = chord;
    tight.notes[0].length = 2 * MidiPattern::minimumLength;
    studio::strumMidiNotes(tight, voices, {.spread = 1.0, .ends = MidiStrum::Ends::fixed});
    if (!tight.valid() || !near(tight.notes[0].length, MidiPattern::minimumLength, 1.e-9) ||
        !near(tight.notes[0].beat + tight.notes[0].length, chord.notes[0].beat + 2 * MidiPattern::minimumLength) ||
        !(tight.notes[2].beat < tight.notes[3].beat && tight.notes[3].beat < tight.notes[0].beat))
        return 2992;
    MidiPattern clipEdge;
    clipEdge.notes = {{3.5, 0.5, 60}, {3.5, 0.5, 64}, {3.5, 0.5, 67}};
    studio::strumMidiNotes(clipEdge, {}, {});
    if (!clipEdge.valid() || !near(clipEdge.notes[2].beat + clipEdge.notes[2].length, clipEdge.beats) ||
        !near(clipEdge.notes[2].length, 0.375) || !near(clipEdge.notes[1].beat, 3.5625))
        return 2993;

    MidiPattern phrase;
    phrase.notes = {{2.5, 0.25, 64}, {1, 0.125, 61}, {0.5, 0.0625, 60}, {2, 0.125, 63},
                    {1.5, 2.0, 62}, {1.5, 0.25, 67, 112, 2}, {3, 0.125, 65}};
    const std::set<int> timing{0, 1, 2, 3, 4, 5};
    auto faster = phrase;
    auto slower = phrase;
    studio::rampMidiNotes(faster, timing, -0.5);
    studio::rampMidiNotes(slower, timing, 0.5);
    if (!faster.valid() || !slower.valid() || !near(faster.notes[1].beat, 1.375) || !near(faster.notes[3].beat, 2.375) ||
        !near(slower.notes[1].beat, 0.625) || !near(slower.notes[3].beat, 1.625))
        return 2994;
    for (const auto* draft : {&faster, &slower})
        if (draft->notes[0] != phrase.notes[0] || draft->notes[2] != phrase.notes[2] ||
            draft->notes[6] != phrase.notes[6] || draft->notes[4].beat != draft->notes[5].beat ||
            !near(draft->notes[4].beat + draft->notes[4].length, 3.5))
            return 2995;
    auto unchanged = phrase;
    studio::rampMidiNotes(unchanged, timing, 0);
    studio::rampMidiNotes(unchanged, {0, 2}, 1);
    if (unchanged != phrase) return 2996;

    auto session = std::make_unique<Session>();
    session->setTempo(120);
    const auto row = session->addTrack("Timing", true);
    if (row != 0) return 2997;
    const auto owner = session->arrangement().tracks.front().id;
    MidiClip a{juce::Uuid{}, owner, "Strummed chord", 0, 4, std::make_shared<const MidiPattern>(chord)};
    MidiClip b{juce::Uuid{}, owner, "Timing ramp", 4, 4, std::make_shared<const MidiPattern>(phrase)};
    if (!session->putMidiClip(a) || !session->putMidiClip(b)) return 2998;
    const auto original = session->arrangement();
    a.pattern = std::make_shared<const MidiPattern>(rising);
    b.pattern = std::make_shared<const MidiPattern>(slower);
    if (!session->editMidiClips({a, b}, {}, original.revision) ||
        !session->undo() || session->arrangement().midiClips != original.midiClips || !session->redo())
        return 2999;
    const auto folder = root.getChildFile("Note timing");
    const auto project = folder.getChildFile("Project.udaw");
    if (session->saveProject(project).isNotEmpty()) return 3000;
    session = std::make_unique<Session>();
    if (session->openProject(project).isNotEmpty() || session->arrangement().midiClips != std::vector{a, b}) return 3001;

    const auto path = folder.getChildFile("Timing.mid");
    if (session->exportMidi(path, {}, owner).isNotEmpty()) return 3002;
    juce::MidiFile midi;
    const auto stream = path.createInputStream();
    if (!stream || !midi.readFrom(*stream) || midi.getNumTracks() != 2 || midi.getTimeFormat() != 960) return 3003;
    const auto checkNotes = [&](const MidiClip& clip) {
        const auto* track = midi.getTrack(1);
        for (const auto& note : clip.pattern->notes)
        {
            bool found = false;
            const auto start = (clip.beat + note.beat) * 960;
            const auto end = start + note.length * 960;
            for (const auto* event : *track)
                if (event->message.isNoteOn() && event->message.getChannel() == note.channel &&
                    event->message.getNoteNumber() == note.key && near(event->message.getTimeStamp(), start) &&
                    event->noteOffObject && near(event->noteOffObject->message.getTimeStamp(), end))
                    found = true;
            if (!found) return false;
        }
        return true;
    };
    if (!checkNotes(a) || !checkNotes(b)) return 3004;

    // The transformed middle note starts at 2.3125 seconds. The preceding short note has ended.
    session->seek(2.31);
    session->togglePlayback();
    juce::AudioBuffer<float> block(2, 512);
    tick(*session, block, block.getNumSamples());
    return block.getMagnitude(0, 0, 64) < 0.0001f && block.getMagnitude(0, 256, 256) > 0.001f ? 0 : 3005;
}
}
