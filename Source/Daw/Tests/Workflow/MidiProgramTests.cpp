#include "WorkflowCases.h"
#include <algorithm>
#include <cstdio>

namespace workflow_tests
{
namespace
{
template <size_t Size>
bool containsBytes(const juce::File& file, const std::array<juce::uint8, Size>& bytes)
{
    juce::MemoryBlock wire;
    if (!file.loadFileAsData(wire) || wire.getSize() < Size) return false;
    const auto* first = static_cast<const juce::uint8*>(wire.getData());
    const auto* end = first + wire.getSize();
    return std::search(first, end, bytes.begin(), bytes.end()) != end;
}

bool recordPrograms(const juce::File& root, studio::MidiProcessorSettings::Tap tap)
{
    using Message = juce::MidiMessage;
    auto session = std::make_unique<Session>();
    session->setTempo(120);
    if (session->addTrack("Programs", true) != 0) return false;
    auto track = session->arrangement().tracks.front();
    track.midiInput = "Keyboard";
    track.midiProcessors.tap = tap;
    if (!session->setTrackSettings(0, track)) return false;
    session->setMidiMonitorTracks({track.id}, track.id);
    if (session->record({RecordRoute{0, 0, {}, true}}, 0).isNotEmpty()) return false;
    juce::AudioBuffer<float> output(2, 3000);
    session->receiveMidi(track.midiInput, Message::controllerEvent(1, 0, 6));
    session->receiveMidi(track.midiInput, Message::programChange(1, 0));
    session->receiveMidiForTrack(track.id, Message::programChange(10, 127));
    session->receiveMidi(track.midiInput, Message::noteOn(1, 60, static_cast<juce::uint8>(99)));
    tick(*session, output, 3000);
    session->receiveMidi(track.midiInput, Message::noteOff(1, 60));
    session->receiveMidiForTrack(track.id, Message::programChange(1, 127));
    session->receiveMidi(track.midiInput, Message::programChange(10, 0));
    session->receiveMidiForTrack(track.id, Message::noteOn(10, 36, static_cast<juce::uint8>(96)));
    tick(*session, output, 3000);
    session->receiveMidiForTrack(track.id, Message::noteOff(10, 36));
    tick(*session, output, 3000);
    std::vector<int> tracks;
    if (session->finishRecording(tracks).isNotEmpty() || tracks != std::vector{0}) return false;
    const auto recorded = session->arrangement().midiClips;
    const std::vector<MidiControl> controls {
        {0, 0xb0, 0, 6}, {0, 0xc0, 0}, {0, 0xc9, 127}, {0.125, 0xc0, 127}, {0.125, 0xc9, 0}};
    if (recorded.size() != 1 || recorded[0].pattern->controls != controls || recorded[0].pattern->notes.size() != 2 ||
        !session->undo() || !session->arrangement().midiClips.empty() || !session->redo()) return false;
    const auto folder = root.getChildFile(tap == studio::MidiProcessorSettings::Tap::raw ? "Raw programs" : "Processed programs");
    const auto project = folder.getChildFile("Project.udaw");
    const auto file = folder.getChildFile("Programs.mid");
    if (session->saveProject(project, true).isNotEmpty()) return false;
    session = std::make_unique<Session>();
    if (session->openProject(project).isNotEmpty() || session->arrangement().midiClips != recorded ||
        session->exportMidi(file).isNotEmpty()) return false;

    // Check the actual SMF payload, before JUCE has the opportunity to reorder same-tick notes.
    constexpr std::array<juce::uint8, 13> onset {0xb0, 0, 6, 0, 0xc0, 0, 0, 0xc9, 127, 0, 0x90, 60, 99};
    if (!containsBytes(file, onset)) return false;
    session = std::make_unique<Session>();
    if (session->importMidi(file, 0).isNotEmpty()) return false;
    const auto loaded = session->arrangement().midiClips;
    return loaded.size() == 1 && loaded.front().pattern->controls == controls && loaded.front().pattern->notes.size() == 2 &&
           loaded.front().pattern->notes.front().channel == 1 && loaded.front().pattern->notes.back().channel == 10;
}

bool collidingEvents(const juce::File& root)
{
    Session session;
    if (session.addTrack({}, true) != 0) return false;
    const auto track = session.arrangement().tracks.front().id;
    auto notes = std::make_shared<MidiPattern>();
    notes->notes = {{1, 0.25, 60, 100, 1}};
    auto changes = std::make_shared<MidiPattern>();
    changes->controls = {{0, 0xc0, 64}, {0, 0xc0, 121}, {0, 0xc0, 127}};
    if (!session.putMidiClip({juce::Uuid{}, track, "Earlier clip", 0, 2, notes}) ||
        !session.putMidiClip({juce::Uuid{}, track, "Rounding collision", 1.0004, 1, changes})) return false;
    const auto file = root.getChildFile("Program collision.mid");
    // JUCE uses running status for the second and third Program Change.
    constexpr std::array<juce::uint8, 10> seam {0xc0, 64, 0, 121, 0, 127, 0, 0x90, 60, 100};
    return session.exportMidi(file).isEmpty() && containsBytes(file, seam);
}

bool exportBankAtRangeStart(const juce::File& root)
{
    Session session;
    session.setTempo(120);
    if (session.addTrack({}, true) != 0) return false;
    const auto track = session.arrangement().tracks.front().id;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->controls = {{0, 0xb0, 0, 6}, {0.125, 0xb0, 32, 9}, {0.25, 0xb0, 121, 0},
                         {0.5, 0xc0, 42}, {0.75, 0xb0, 0, 7}, {0.75, 0xb0, 32, 10}};
    pattern->notes = {{1, 0.25, 60, 100, 1}};
    if (!session.putMidiClip({juce::Uuid{}, track, "Banked program", 0, 4, pattern})) return false;
    const auto file = root.getChildFile("Banked range.mid");
    constexpr std::array<juce::uint8, 23> onset {0xb0, 121, 0, 0, 0, 6, 0, 32, 9, 0, 0xc0, 42,
                                                 0, 0xb0, 0, 7, 0, 32, 10, 0, 0x90, 60, 100};
    return session.exportMidi(file, {}, track, {0.5, 1.0}).isEmpty() && containsBytes(file, onset);
}

bool slicePrograms()
{
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 2;
    pattern->controls = {{0.25, 0xc0, 0}, {0.5, 0xc9, 127}, {1, 0xc0, 64}, {1.25, 0xc0, 121}, {1.5, 0xc9, 0}};
    const MidiClip clip {juce::Uuid{}, juce::Uuid{}, "Programs", 0, 6, pattern};
    const auto part = sliceMidiClip(clip, 4.125, 4.375, 0, false);
    if (!part || part->pattern->controls.size() != 3) return false;
    const auto& sliced = part->pattern->controls;
    if (std::find(sliced.begin(), sliced.end(), MidiControl{0, 0xc0, 121}) == sliced.end() ||
        std::find(sliced.begin(), sliced.end(), MidiControl{0, 0xc9, 0}) == sliced.end() ||
        sliced.back() != MidiControl{0.125, 0xc0, 0}) return false;
    MidiPattern invalid;
    invalid.controls = {{0, 0xc0, 128}};
    if (invalid.valid()) return false;
    invalid.controls = {{0, 0xc9, 127, 1}};
    return !invalid.valid();
}
}

int exerciseMidiPrograms(const juce::File& root)
{
    const auto fail = [](const char* detail) { std::fprintf(stderr, "MIDI programs: %s\n", detail); return 3360; };
    if (!slicePrograms()) return fail("per-channel carry on a repeated slice or malformed program validation");
    if (!exportBankAtRangeStart(root)) return fail("range export bank selection before program and note");
    if (!collidingEvents(root)) return fail("cross-clip same-tick wire order");
    if (!recordPrograms(root, studio::MidiProcessorSettings::Tap::raw)) return fail("raw capture and round trip");
    if (!recordPrograms(root, studio::MidiProcessorSettings::Tap::processed)) return fail("processed capture and round trip");
    return 0;
}
}
