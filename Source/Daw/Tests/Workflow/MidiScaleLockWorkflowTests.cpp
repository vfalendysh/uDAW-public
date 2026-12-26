#include "WorkflowCases.h"
#include "../../Bounce.h"

namespace workflow_tests
{
namespace
{
using studio::MidiProcessorSettings;
using studio::ScaleLockMode;

bool testHeldRoutes()
{
    studio::LiveMidiProcessor live;
    MidiProcessorSettings settings;
    const studio::MidiProcessorTime cMajor{0, 0, MusicalKey{0, 0}};
    const studio::MidiProcessorTime dMajor{2, 4, MusicalKey{2, 0}};
    const studio::MidiProcessorTime chromatic{4, 8, MusicalKey{}};
    const auto on = [](int pitch) { return juce::MidiMessage::noteOn(1, pitch, static_cast<juce::uint8>(85)); };
    const auto off = [](int pitch) { return juce::MidiMessage::noteOff(1, pitch); };
    const auto first = live.process(settings, cMajor, on(61));
    if (!first || first->message.getNoteNumber() != 60 || live.process(settings, cMajor, on(60)) ||
        live.process(settings, dMajor, off(61))) return false;
    const auto finalRelease = live.process(settings, dMajor, off(60));
    if (!finalRelease || !finalRelease->message.isNoteOff() || finalRelease->message.getNoteNumber() != 60)
        return false;
    const auto noKey = live.process(settings, chromatic, on(61));
    const auto afterKey = live.process(settings, cMajor, off(61));
    if (!noKey || !afterKey || noKey->message.getNoteNumber() != 61 || afterKey->message.getNoteNumber() != 61) return false;
    const auto unguarded = live.process(settings, {}, on(61));
    const auto afterModeChange = live.process(settings, cMajor, off(61));
    if (!unguarded || !afterModeChange || unguarded->message.getNoteNumber() != 61 ||
        afterModeChange->message.getNoteNumber() != 61) return false;
    const auto mapped = live.process(settings, cMajor, on(61));
    const auto pedal = live.process(settings, dMajor, juce::MidiMessage::controllerEvent(1, 64, 127));
    const auto unmappedModeRelease = live.process(settings, {}, off(61));
    if (!mapped || !pedal || !unmappedModeRelease || mapped->message.getNoteNumber() != 60 ||
        pedal->message.getControllerNumber() != 64 || pedal->message.getControllerValue() != 127 ||
        unmappedModeRelease->message.getNoteNumber() != 60) return false;
    settings.slots.push_back({juce::Uuid{}, studio::MidiProcessorSlot::testTransform, {}, false});
    const studio::MidiProcessorTime dFlatMajor{0, 0, MusicalKey{1, 0}};
    const auto afterChain = live.process(settings, dFlatMajor, on(120));
    const auto afterChainOff = live.process(settings, dMajor, off(120));
    return afterChain && afterChainOff && afterChain->message.getNoteNumber() == 126 &&
        afterChainOff->message.getNoteNumber() == 126 && near(afterChain->delay, 0.01) && near(afterChainOff->delay, 0.01);
}

bool addHarmony(Session& session)
{
    TempoChange c{1, 120, {1, 4}}, d{2, 120, {1, 4}}, chromatic{3, 120, {1, 4}};
    c.overrides.key = {0, 0};
    d.overrides.key = {2, 0};
    return session.setTempoChange(1, c) && session.setTempoChange(2, d) && session.setTempoChange(3, chromatic);
}

int captureAcrossHarmony(const juce::File& root, MidiProcessorSettings::Tap tap)
{
    auto session = std::make_unique<Session>();
    session->setTempo(120);
    if (!addHarmony(*session) || session->addTrack("Scale-locked input", true) != 0) return 3142;
    auto track = session->arrangement().tracks.front();
    track.midiInput = "Scale test input";
    track.midiScaleLock = ScaleLockMode::editingAndLive;
    track.midiProcessors.tap = tap;
    track.midiProcessors.slots.push_back({juce::Uuid{}, studio::MidiProcessorSlot::testTransform, {}, false});
    if (!session->setTrackSettings(0, track)) return 3143;
    session->setMidiMonitorTracks({track.id}, track.id);
    if (session->record({RecordRoute{0, 0, {}, true}}, 0).isNotEmpty()) return 3144;
    juce::AudioBuffer<float> block(2, 480);
    for (int i = 0; i < 48; ++i) tick(*session, block, 480);
    const auto on = juce::MidiMessage::noteOn(1, 61, static_cast<juce::uint8>(100));
    const auto off = juce::MidiMessage::noteOff(1, 61);
    session->receiveMidi(track.midiInput, on);
    for (int i = 0; i < 4; ++i) tick(*session, block, 480);
    session->receiveMidiForTrack(track.id, off);
    session->receiveMidiForTrack(track.id, on);
    for (int i = 0; i < 6; ++i) tick(*session, block, 480);
    session->receiveMidi(track.midiInput, off);
    for (int i = 0; i < 4; ++i) tick(*session, block, 480);
    std::vector<int> recorded;
    if (session->finishRecording(recorded).isNotEmpty() || recorded != std::vector{0}) return 3145;
    const auto project = session->arrangement();
    if (project.midiClips.size() != 1 || project.midiClips.front().pattern->notes.size() != 2) return 3146;
    const auto clip = project.midiClips.front();
    const auto& notes = clip.pattern->notes;
    const auto processed = tap == MidiProcessorSettings::Tap::processed;
    if (notes[0].key != (processed ? 72 : 61) || notes[1].key != (processed ? 73 : 61) ||
        notes[0].processed != processed || notes[1].processed != processed ||
        !near(notes[0].length, 0.08) || !near(notes[1].length, 0.12) ||
        !(notes[0].beat < 1 && notes[1].beat > 1)) return 3147;

    track.midiScaleLock = ScaleLockMode::highlight;
    if (!session->setTrackSettings(0, track) || !session->undo() ||
        session->arrangement().tracks.front().midiScaleLock != ScaleLockMode::editingAndLive ||
        !session->redo() || session->arrangement().tracks.front().midiScaleLock != ScaleLockMode::highlight ||
        !session->undo()) return 3148;
    const auto folder = root.getChildFile(processed ? "Scale lock printed" : "Scale lock raw");
    const auto file = folder.getChildFile("Project.udaw");
    if (session->saveProject(file).isNotEmpty()) return 3149;
    session = std::make_unique<Session>();
    if (session->openProject(file).isNotEmpty()) return 3150;
    const auto reopened = session->arrangement();
    if (reopened.tracks.front().midiScaleLock != ScaleLockMode::editingAndLive ||
        reopened.tracks.front().midiProcessors != track.midiProcessors || reopened.midiClips.front() != clip)
        return 3151;
    const auto midiFile = folder.getChildFile("Scale lock.mid");
    if (session->exportMidi(midiFile, {}, track.id).isNotEmpty()) return 3152;
    juce::MidiFile midi;
    const auto stream = midiFile.createInputStream();
    if (!stream || !midi.readFrom(*stream) || midi.getNumTracks() != 2) return 3153;
    std::vector<int> actualPitches;
    for (const auto* event : *midi.getTrack(1))
        if (event->message.isNoteOn()) actualPitches.push_back(event->message.getNoteNumber());
    if (actualPitches != std::vector{processed ? 72 : 73, 73}) return 3154;

    InstrumentBounce bounce;
    if (session->prepareInstrumentBounce(track.id, false, bounce).isNotEmpty()) return 3155;
    bounce.render();
    const auto attack = static_cast<int>(std::llround(0.49 * bounce.rate)) - static_cast<int>(bounce.firstFrame);
    if (!bounce.source || attack < 256 || bounce.source->frameCount() < attack + 512 ||
        bounce.source->samples.getMagnitude(0, attack - 256, 128) > 0.00001f ||
        bounce.source->samples.getMagnitude(0, attack + 16, 256) < 0.001f) return 3156;
    return 0;
}

bool switchesMonitorWithSustain()
{
    auto session = std::make_unique<Session>();
    if (!addHarmony(*session) || session->addTrack("Scale monitor", true) != 0 ||
        session->addTrack("Other monitor", true) != 1) return false;
    const auto tracks = session->arrangement().tracks;
    auto source = tracks[0];
    source.midiScaleLock = ScaleLockMode::editingAndLive;
    source.midiInput = "Scale monitor input";
    if (!session->setTrackSettings(0, source)) return false;
    session->setMidiMonitorTracks({source.id}, source.id);
    session->receiveMidi(source.midiInput, juce::MidiMessage::controllerEvent(1, 64, 127));
    session->receiveMidi(source.midiInput, juce::MidiMessage::noteOn(1, 61, static_cast<juce::uint8>(100)));
    juce::AudioBuffer<float> block(2, 512);
    tick(*session, block, 512);
    if (block.getMagnitude(0, 0, 512) < 0.001f) return false;
    session->setMidiMonitorTracks({tracks[1].id}, tracks[1].id);
    session->receiveMidi(source.midiInput, juce::MidiMessage::noteOff(1, 61));
    for (int i = 0; i < 16; ++i) tick(*session, block, 512);
    return block.getMagnitude(0, 0, 512) < 0.00001f;
}
}

int exerciseMidiScaleLock(const juce::File& root)
{
    if (MusicalKey{}.nearestMidiPitch(61) != 61 || MusicalKey{0, 0}.nearestMidiPitch(61) != 60 ||
        MusicalKey{2, 0}.nearestMidiPitch(0) != 1 || MusicalKey{1, 0}.nearestMidiPitch(127) != 126)
        return 3140;
    if (!testHeldRoutes()) return 3141;
    for (const auto tap : {MidiProcessorSettings::Tap::raw, MidiProcessorSettings::Tap::processed})
        if (const auto result = captureAcrossHarmony(root, tap); result != 0) return result;
    return switchesMonitorWithSustain() ? 0 : 3157;
}
}
