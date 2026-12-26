#include "WorkflowCases.h"
#include "../../PluginHost.h"
#include <iostream>

namespace workflow_tests
{
// The CLAP host test supplies a restored effect with a gain of 0.25 and a live synth.
int exerciseDropTrackPlugins(Session& session)
{
    const auto failure = [](const char* step) {
        std::cerr << "Drop on new track: " << step << std::endl;
        return 2870;
    };
    if (session.addTrack({}, false, true) != 2 || session.addTrack({}, false, true) != 3)
        return failure("could not add the group and send bus");
    auto routing = session.arrangement();
    const auto group = routing.tracks[2].id;
    const auto bus = routing.tracks[3].id;
    auto track = routing.tracks[0];
    track.sends[0] = {bus, 0.375f, BusSend::Point::preFader};
    if (!session.setTrackSettings(0, track) || !session.setTrackOutput(track.id, group))
        return failure("could not set up the audio route");
    routing = session.arrangement();
    routing.tracks[0].cueSends[0] = {0.75f, -0.25f};
    if (!session.setCueMixes(routing.tracks, defaultCueMasters, routing.revision))
        return failure("could not assign the headphone cue");

    auto signal = std::make_shared<AudioSource>();
    signal->name = "Routed pulse";
    signal->rate = rate;
    signal->samples.setSize(2, 4800);
    for (int channel = 0; channel < 2; ++channel)
        juce::FloatVectorOperations::fill(signal->samples.getWritePointer(channel), 0.4f, 4800);
    Session::buildPeaks(*signal);
    int index = -1;
    if (session.pasteClip({signal, 0, 0, 0.1}, 0, 0, index).isNotEmpty())
        return failure("could not add the pulse");
    const auto original = session.arrangement();
    Session::ClipTrackDropResult audio;
    if (session.dropClipsOnNewTracks({{index}, {}, 0.25, true}, original.revision, audio).isNotEmpty() ||
        audio.tracks.size() != 1 || audio.audio.size() != 1 || audio.insertsPending)
        return failure("could not copy the audio onto a matching track");

    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes.push_back({0, 0.5, 69, 100, 1});
    const juce::Uuid noteClip;
    if (!session.putMidiClip({noteClip, original.tracks[1].id, "Pulse", 2, 4, pattern}))
        return failure("could not add the MIDI part");
    Session::ClipTrackDropResult midi;
    if (session.dropClipsOnNewTracks({{}, {noteClip}, 4, false}, session.revision(), midi).isNotEmpty() ||
        midi.tracks.size() != 1 || midi.midi != std::vector{noteClip} || midi.insertsPending)
        return failure("could not move the MIDI part onto a matching track");

    const auto matches = [&](const Arrangement& project) {
        if (project.tracks.size() != 6 || project.clips.size() != 2 || project.midiClips.size() != 1) return false;
        const auto& copy = project.tracks[4];
        const auto& instrument = project.tracks[5];
        const auto& notes = project.midiClips.front();
        if (copy.id != audio.tracks[0] || copy.outputGroup != group || copy.sends != original.tracks[0].sends ||
            copy.cueSends != original.tracks[0].cueSends || copy.plugins.size() != 1 || project.tracks[0].plugins.size() != 1 ||
            project.clips.back().track != 4 || !near(project.clips.back().start, 0.25) ||
            instrument.id != midi.tracks[0] || !instrument.instrument || !instrument.instrument->live ||
            !project.tracks[1].instrument || instrument.instrument->live == project.tracks[1].instrument->live ||
            notes.id != noteClip || notes.track != instrument.id || !near(notes.beat, 6)) return false;
        const auto& effect = copy.plugins.front().live;
        if (!effect || effect == project.tracks[0].plugins.front().live) return false;
        std::array<float, 128> left, right;
        left.fill(0.4f);
        right.fill(-0.8f);
        effect->process(left.data(), right.data(), static_cast<int>(left.size()), 0, rate, {120, {}, {}});
        return near(left.back(), 0.1f) && near(right.back(), -0.2f);
    };
    if (!matches(session.arrangement())) return failure("the copied route or plug-in state was incorrect");

    const juce::TemporaryFile folder(".udaw-drop");
    const auto root = folder.getFile();
    const juce::ScopeGuard cleanup{[&] {
        if (root.isAChildOf(juce::File::getSpecialLocation(juce::File::tempDirectory))) root.deleteRecursively();
    }};
    const auto project = root.getChildFile("Routed.udaw");
    auto reopened = std::make_unique<Session>();
    if (session.saveProject(project, true).isNotEmpty() || reopened->openProject(project).isNotEmpty() ||
        !matches(reopened->arrangement()))
        return failure("save and reopen did not preserve the copied settings");
    return 0;
}
}
