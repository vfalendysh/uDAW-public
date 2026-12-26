#include "Session.h"
#include "ClipAutomation.h"

#include "EditLockChecks.h"
#include "Mixer.h"
#include "PluginHost.h"
#include "TrackCopySettings.h"

#include <map>
#include <set>
#include <tuple>

juce::String Session::dropClipsOnNewTracks(const ClipTrackDrop& drop, uint64_t expectedRevision,
                                         ClipTrackDropResult& result) try
{
    if (drop.audio.empty() && drop.midi.empty()) return "Choose audio clips or MIDI clips to drop.";
    if (!drop.audio.empty() && !drop.midi.empty()) return "Drop audio and MIDI clips separately.";
    if (!std::isfinite(drop.offset)) return "Choose a valid drop position.";

    Arrangement copy;
    TrackCopyMove moves;
    std::set<int> sourceRows;
    double workingRate = 0;
    bool skipPlugins = false;
    ClipTrackDropResult completed;
    size_t trackCount = 0;
    struct FollowDrop { AutomationClipSpan source; int row; double shift; bool musical; };
    std::vector<FollowDrop> follow;
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty() || state.revision != expectedRevision)
            return "The project changed before the clips could be dropped.";

        std::set<int> selectedAudio;
        std::set<std::tuple<int, int, juce::Uuid>> selectedAudioTakes;
        for (const auto index : drop.audio)
        {
            if (!editableClip(index, true) || !selectedAudio.insert(index).second)
                return "The selected audio clips are locked or unavailable.";
            const auto& clip = state.clips[static_cast<size_t>(index)];
            if (clip.lane == Clip::frozenLane || !state.tracks[static_cast<size_t>(clip.track)].acceptsAudio())
                return "The selected audio clips cannot create an audio track.";
            if (clip.start + drop.offset < -1.e-9 || clip.end() + drop.offset > maxTime + 1.e-9)
                return "The dropped audio would exceed the timeline.";
            if (clip.lane > 0) selectedAudioTakes.emplace(clip.track, clip.lane, clip.source->id);
            sourceRows.insert(clip.track);
        }
        for (const auto index : drop.audio)
        {
            auto clip = state.clips[static_cast<size_t>(index)];
            clip.start = std::clamp(clip.start + drop.offset, 0.0, maxTime - clip.duration());
            if (clip.compSource && !selectedAudioTakes.contains({clip.track, clip.compSource->lane, clip.compSource->id}))
                clip.compSource.reset();
            moves.audio.emplace_back(index, std::move(clip));
        }

        const std::set<juce::Uuid> selectedMidi(drop.midi.begin(), drop.midi.end());
        if (selectedMidi.size() != drop.midi.size()) return "The selected MIDI clips are unavailable.";
        const auto limit = state.timing().quarterAtTime(maxTime);
        for (size_t index = 0; index < state.midiClips.size(); ++index)
        {
            auto clip = state.midiClips[index];
            if (!selectedMidi.contains(clip.id)) continue;
            const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const auto& item) { return item.id == clip.track; });
            if (track == state.tracks.end() || !track->isMidi || track->frozen || studio::lockedClip(state, clip))
                return "The selected MIDI clips are locked or unavailable.";
            if (clip.beat + drop.offset < -1.e-9 || clip.end() + drop.offset > limit + 1.e-9)
                return "The dropped MIDI clips would exceed the timeline.";
            clip.beat = std::clamp(clip.beat + drop.offset, 0.0, limit - clip.length);
            if (clip.compSource && !selectedMidi.contains(clip.compSource->id)) clip.compSource.reset();
            moves.midi.emplace_back(static_cast<int>(index), std::move(clip));
            sourceRows.insert(static_cast<int>(track - state.tracks.begin()));
        }
        if (moves.midi.size() != selectedMidi.size()) return "The selected MIDI clips are unavailable.";

        trackCount = state.tracks.size();
        if (trackCount + sourceRows.size() > 64) return "The project supports up to 64 tracks.";
        if (drop.copy && state.midiClips.size() + moves.midi.size() > 4096) return "The project has reached its MIDI clip limit.";
        std::map<int, int> localRows;
        for (const auto row : sourceRows)
        {
            localRows.emplace(row, static_cast<int>(copy.tracks.size()));
            auto& track = copy.tracks.emplace_back(state.tracks[static_cast<size_t>(row)]);
            studio::clearCopiedTrackAutomation(track);
            track.autoScore.reset();
            track.editGroup = juce::Uuid::null();
            track.monitor = false;
            track.mix.solo = false;
        }
        if (followClipAutomation)
        {
            for (const auto& [index, clip] : moves.audio)
            {
                const auto& original = state.clips[static_cast<size_t>(index)];
                follow.push_back({studio::clipAutomationSpan(state, original), localRows.at(original.track),
                                  clip.start - original.start, false});
            }
            for (const auto& [index, clip] : moves.midi)
            {
                const auto& original = state.midiClips[static_cast<size_t>(index)];
                const auto track = std::find_if(state.tracks.begin(), state.tracks.end(),
                    [&](const auto& row) { return row.id == original.track; });
                follow.push_back({studio::clipAutomationSpan(original), localRows.at(static_cast<int>(track - state.tracks.begin())),
                                  clip.beat - original.beat, true});
            }
        }
        for (auto& item : moves.audio) item.second.track = localRows.at(item.second.track);
        if (drop.copy)
        {
            for (auto& item : moves.audio) copy.clips.push_back(std::move(item.second));
            for (auto& item : moves.midi) copy.midiClips.push_back(std::move(item.second));
            moves = {};
        }
        workingRate = rate;
        skipPlugins = skipSavedPlugins;
    }

    for (auto& track : copy.tracks)
    {
        completed.insertsPending |= !PluginRuntime::cloneTrackPlugins(track, workingRate);
        if (!skipPlugins) PluginRuntime::loadStockInserts(track, workingRate);
    }
    auto prepared = std::make_unique<Mixer>(workingRate, trackCount + copy.tracks.size());

    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || rate != workingRate || skipSavedPlugins != skipPlugins)
        return "The project changed while preparing the new tracks.";
    std::vector<Track> automationDestinations;
    std::vector<studio::ClipAutomationTransfer> transfers;
    if (followClipAutomation && !follow.empty())
    {
        automationDestinations = copy.tracks;
        for (auto& track : automationDestinations) track.id = juce::Uuid{};
        for (const auto& edit : follow)
            transfers.push_back({edit.source.track, edit.source.interval, edit.shift, edit.musical, drop.copy,
                                 automationDestinations[static_cast<size_t>(edit.row)].id});
    }
    auto automation = studio::stageClipAutomation(state, transfers, automationDestinations);
    if (!automation) return "The dropped automation would exceed the lane point limit.";
    const auto firstAudio = state.clips.size();
    const auto firstMidi = state.midiClips.size();
    completed.audio.reserve(drop.audio.size());
    completed.midi.reserve(drop.midi.size());
    if (const auto error = insertTrackCopies(std::move(copy), static_cast<int>(trackCount), completed.tracks, drop.copy ? " Copy" : " Clips",
                                             std::move(moves), std::move(prepared)); error.isNotEmpty())
        return error;
    automationFollowNotice |= studio::applyClipAutomation(state, std::move(*automation));
    if (drop.copy)
    {
        for (size_t index = firstAudio; index < state.clips.size(); ++index)
            completed.audio.push_back(static_cast<int>(index));
        for (size_t index = firstMidi; index < state.midiClips.size(); ++index)
            completed.midi.push_back(state.midiClips[index].id);
    }
    else
    {
        completed.audio.assign(drop.audio.begin(), drop.audio.end());
        completed.midi.assign(drop.midi.begin(), drop.midi.end());
    }
    result = std::move(completed);
    return {};
}
catch (const std::bad_alloc&)
{
    return "Could not allocate audio and plug-in state for the new tracks.";
}
