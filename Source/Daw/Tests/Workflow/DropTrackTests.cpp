#include "WorkflowCases.h"

namespace workflow_tests
{
int exerciseDropTrackClips()
{
    Session session;
    auto source = std::make_shared<AudioSource>();
    source->name = "Grouped samples";
    source->rate = rate;
    source->samples.setSize(1, 2000);
    juce::FloatVectorOperations::fill(source->samples.getWritePointer(0), 0.125f, 2000);
    Session::buildPeaks(*source);
    const juce::Uuid group;
    Clip a {source, 481 / rate, 17 / rate, 250 / rate};
    Clip b {source, 2308 / rate, 41 / rate, 931 / rate, 1, false, 1};
    a.clipGroup = b.clipGroup = group;
    std::vector<int> audio;
    if (session.pasteClips({a, b}, 0, a.start, audio).isNotEmpty() || audio != std::vector<int>{0, 1}) return 2863;
    auto channel = session.arrangement().tracks[1];
    channel.mix.gain = 0.5f;
    if (!session.setTrackSettings(1, channel)) return 2864;

    const auto midiIndex = session.addTrack({}, true);
    if (midiIndex != 2) return 2865;
    const auto midiTrack = session.arrangement().tracks[static_cast<size_t>(midiIndex)].id;
    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0.125, 0.125, 60, 100, 1}};
    pattern->beats = 1;
    const MidiClip midiA {juce::Uuid{}, midiTrack, "First", 1.25, 1, pattern};
    const MidiClip midiB {juce::Uuid{}, midiTrack, "Second", 3.75, 1, pattern};
    if (!session.putMidiClip(midiA) || !session.putMidiClip(midiB)) return 2866;
    const auto original = session.arrangement();

    Session::ClipTrackDropResult result;
    if (session.dropClipsOnNewTracks({audio, {midiA.id}, 0.1, false}, original.revision, result).isEmpty() ||
        session.dropClipsOnNewTracks({audio, {}, 0.1, false}, original.revision + 1, result).isEmpty() ||
        session.dropClipsOnNewTracks({audio, {}, -1, false}, original.revision, result).isEmpty() ||
        session.revision() != original.revision)
        return 2867;

    const auto checkAudio = [&](const Arrangement& edited, bool copy) {
        if (edited.tracks.size() != 5 || result.tracks.size() != 2 || result.audio.size() != 2 ||
            edited.clips.size() != (copy ? 4 : 2) || edited.tracks[4].mix.gain != channel.mix.gain) return false;
        for (size_t index = 0; index < audio.size(); ++index)
        {
            const auto& old = original.clips[index];
            const auto& placed = edited.clips[static_cast<size_t>(result.audio[index])];
            if (placed.track != static_cast<int>(index) + 3 || placed.source != old.source ||
                std::llround((placed.start - old.start) * rate) != 2833 ||
                std::llround((placed.end() - old.end()) * rate) != 2833 ||
                (copy && edited.clips[index] != old) ||
                (copy ? placed.clipGroup == old.clipGroup : placed.clipGroup != old.clipGroup))
                return false;
        }
        return edited.clips[static_cast<size_t>(result.audio[0])].clipGroup ==
               edited.clips[static_cast<size_t>(result.audio[1])].clipGroup;
    };
    for (const auto copy : {false, true})
    {
        if (session.dropClipsOnNewTracks({audio, {}, 2833 / rate, copy}, session.revision(), result).isNotEmpty() ||
            !checkAudio(session.arrangement(), copy) ||
            !session.undo() || session.snapshot() != original.clips || session.arrangement().tracks.size() != 3 ||
            !session.redo() || !checkAudio(session.arrangement(), copy) || !session.undo())
            return 2868;
    }

    for (const auto copy : {false, true})
    {
        if (session.dropClipsOnNewTracks({{}, {midiA.id, midiB.id}, 0.75, copy}, session.revision(), result).isNotEmpty() ||
            result.tracks.size() != 1 || result.midi.size() != 2)
            return 2869;
        const auto placed = session.arrangement();
        if (placed.tracks.size() != 4 || !placed.tracks.back().isMidi || placed.midiClips.size() != (copy ? 4 : 2))
            return 2870;
        for (size_t i = 0; i < result.midi.size(); ++i)
        {
            const auto id = result.midi[i];
            const auto before = i == 0 ? midiA : midiB;
            const auto clip = std::find_if(placed.midiClips.begin(), placed.midiClips.end(), [&](const auto& value) { return value.id == id; });
            if (clip == placed.midiClips.end() || clip->track != result.tracks.front() || clip->beat != before.beat + 0.75 ||
                clip->pattern != before.pattern || (copy ? clip->id == before.id : clip->id != before.id)) return 2871;
        }
        if (!session.undo() || session.arrangement().midiClips != original.midiClips ||
            session.arrangement().tracks.size() != original.tracks.size())
            return 2872;
    }
    return 0;
}
}
