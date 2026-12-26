#include "../LauncherPlayback.h"
#include "../ClipLauncher.h"
#include "../Mixer.h"
#include "../PluginHost.h"
#include "../RateBridge.h"
#include "SessionDetail.h"

using studio::LauncherPlayback;
using SessionDetail::toFrame;

namespace
{
LauncherPlayback::Lane* laneFor(LauncherPlayback& playback, const juce::Uuid& track)
{
    for (auto& lane : playback.lanes)
        if (lane.track == track) return &lane;
    for (auto& lane : playback.lanes)
        if (lane.track.isNull()) return &lane;
    return nullptr;
}

int64_t cellEnd(const LauncherPlayback::Cell& cell, TempoMap timing, double rate)
{
    if (const auto* midi = std::get_if<MidiClip>(&cell.media))
        return toFrame(timing.midiTimeAtQuarter(midi->end()), rate);
    return cell.audioStart + cell.audioLength;
}

void setAudioStart(LauncherPlayback::Cell& cell, int64_t start, double rate)
{
    cell.audioStart = start;
    auto& clip = std::get<Clip>(cell.media);
    clip.start = start / rate;
    clip.in = cell.sourceIn;
    clip.out = cell.sourceOut;
}

bool activeLane(const LauncherPlayback::Lane& lane) { return lane.active || lane.pending; }
}

std::vector<Session::LauncherTrackState> Session::launcherTrackStates() const
{
    const std::scoped_lock guard(mutex);
    launcherPlayback->reclaim();
    std::vector<LauncherTrackState> result;
    for (const auto& lane : launcherPlayback->lanes)
        if (activeLane(lane))
            result.push_back({lane.track,
                lane.active ? lane.active->scene : juce::Uuid::null(),
                lane.pending && lane.pending->cell ? lane.pending->cell->scene : juce::Uuid::null(),
                lane.pending && !lane.pending->cell});
    return result;
}

bool Session::hasLauncherPlayback() const
{
    return std::any_of(launcherPlayback->lanes.begin(), launcherPlayback->lanes.end(), activeLane);
}

void Session::clearLauncherPlayback()
{
    if (!hasLauncherPlayback()) return;
    // Avoid a full 64-lane temporary on the audio thread's stack.
    for (auto& lane : launcherPlayback->lanes)
        if (activeLane(lane)) lane.clear();
    launcherPlayback->revision.reset();
}

juce::String Session::launchClipCells(const juce::Uuid& sceneId, std::optional<juce::Uuid> trackId, SceneQuantize grid)
{
    const std::scoped_lock guard(mutex);
    if (looperOnly || !takes.empty() || takeAuditionStart || !state.clipLauncher)
        return "The clip launcher is unavailable.";
    const auto* scene = studio::findLauncherScene(*state.clipLauncher, sceneId);
    if (!scene) return "This scene is unavailable.";
    std::vector<std::pair<juce::Uuid, LauncherPlayback::Cell>> requested;
    for (const auto& item : scene->cells)
    {
        if (trackId && item.track != *trackId) continue;
        const auto* source = studio::findLauncherSource(*state.clipLauncher, item);
        if (!source || !studio::launcherSourceAvailable(*source)) continue;
        const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const auto& row) { return row.id == item.track; });
        if (track == state.tracks.end() || !studio::launcherTrackAccepts(*track, std::holds_alternative<MidiClip>(*source))) continue;
        LauncherPlayback::Cell cell {sceneId, item.id, item.source, {}, item.loop};
        if (const auto* audio = std::get_if<studio::LauncherAudio>(source))
        {
            cell.media = audio->clip;
            cell.sourceIn = audio->clip.in;
            cell.sourceOut = audio->clip.out;
            cell.audioLength = toFrame(audio->clip.duration(), rate);
            if (cell.audioLength <= 0) continue;
        }
        else
        {
            auto midi = std::get<MidiClip>(*source);
            midi.id = item.id;
            midi.track = item.track;
            cell.media = std::move(midi);
        }
        requested.emplace_back(item.track, std::move(cell));
    }
    if (requested.empty()) return "This selection has no playable cells.";
    launcherPlayback->reclaim();

    if (activeScene || queuedScene)
    {
        resetScenePlayback();
        mixer->reset();
        resetPluginsAtBoundary();
    }
    sceneCapturing = false;
    if (!playing) grid = SceneQuantize::immediate;
    const auto boundary = grid == SceneQuantize::immediate ? frame : nextSceneBoundary(grid);
    const auto timing = state.timing();
    launcherPlayback->revision.reset();
    for (auto& [track, cell] : requested)
        if (auto* lane = laneFor(*launcherPlayback, track))
        {
            lane->track = track;
            if (std::holds_alternative<Clip>(cell.media))
            {
                setAudioStart(cell, boundary, rate);
                Mixer::prefetchClip(std::get<Clip>(cell.media), boundary, boundary + SessionDetail::recordingLookAhead(rate), rate, timing);
            }
            lane->queue(std::move(cell), grid, boundary, state.revision);
        }
    if (!playing)
    {
        lastFaderWrite.reset();
        deviceBridge->reset();
        playbackStartDeadline.reset();
    }
    playing = true;
    return {};
}

juce::String Session::returnLauncherToArrangement(std::optional<juce::Uuid> track, SceneQuantize grid)
{
    const std::scoped_lock guard(mutex);
    if (looperOnly || !takes.empty()) return "Finish recording before returning to the arrangement.";
    if (!playing) grid = SceneQuantize::immediate;
    const auto boundary = grid == SceneQuantize::immediate ? frame : nextSceneBoundary(grid);
    for (auto& lane : launcherPlayback->lanes)
    {
        if (!activeLane(lane) || (track && lane.track != *track)) continue;
        if (lane.active)
            lane.pending = LauncherPlayback::Change{nullptr, grid, boundary, state.revision};
        else
            lane.clear();
    }
    if (!playing) updateLauncherPlayback();
    launcherPlayback->reclaim();
    return {};
}

void Session::updateLauncherPlayback()
{
    if (!hasLauncherPlayback()) return;
    const auto changed = launcherPlayback->revision != state.revision;
    launcherPlayback->revision = state.revision;
    const auto timing = state.timing();
    for (auto& lane : launcherPlayback->lanes)
    {
        if (!activeLane(lane)) continue;
        const auto release = [&] {
            if (lane.row < 0) return;
            const auto row = static_cast<size_t>(lane.row);
            const auto& track = state.tracks[row];
            mixer->invalidateLauncherCompensation();
            if (!track.isMidi) return;
            mixer->resetTrackMidi(row, true);
            if (track.instrument && track.instrument->live) track.instrument->live->requestReset();
        };
        if (changed)
        {
            const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const auto& row) { return row.id == lane.track; });
            if (track == state.tracks.end())
            {
                lane.clear();
                continue;
            }
            lane.row = static_cast<int>(track - state.tracks.begin());
            const auto valid = [&](const LauncherPlayback::Cell& cell) {
                const auto* scene = state.clipLauncher ? studio::findLauncherScene(*state.clipLauncher, cell.scene) : nullptr;
                const auto* item = scene ? studio::findLauncherCell(*scene, lane.track) : nullptr;
                return item && item->id == cell.id && item->source == cell.source &&
                    studio::launcherTrackAccepts(*track, std::holds_alternative<MidiClip>(cell.media));
            };
            if (lane.pending)
            {
                if (lane.pending->cell && !valid(*lane.pending->cell)) lane.pending.reset();
                else if (lane.pending->revision != state.revision && lane.pending->grid != SceneQuantize::immediate &&
                         lane.pending->boundary > frame)
                {
                    lane.pending->boundary = nextSceneBoundary(lane.pending->grid);
                    lane.pending->revision = state.revision;
                }
            }
            if (lane.active && !valid(*lane.active))
            {
                lane.active = nullptr;
                release();
            }
        }
        if (lane.pending && lane.pending->boundary <= frame)
        {
            lane.activate();
            release();
            if (lane.active)
            {
                if (auto* midi = std::get_if<MidiClip>(&lane.active->media))
                    midi->beat = timing.midiQuarterAtTime(frame / rate);
                else
                    setAudioStart(*lane.active, frame, rate);
            }
        }
        if (lane.active && cellEnd(*lane.active, timing, rate) <= frame)
        {
            if (!lane.active->loop)
            {
                lane.active = nullptr;
                release();
            }
            else if (auto* midi = std::get_if<MidiClip>(&lane.active->media))
            {
                do { midi->beat += midi->length; } while (cellEnd(*lane.active, timing, rate) <= frame);
                release();
            }
            else
            {
                const auto passed = (frame - lane.active->audioStart) / lane.active->audioLength;
                setAudioStart(*lane.active, lane.active->audioStart + passed * lane.active->audioLength, rate);
                release();
            }
        }
        if (!activeLane(lane)) lane.clear();
    }
}

void Session::moveLauncherAcrossLoop(int64_t from, int64_t to)
{
    if (!hasLauncherPlayback()) return;
    const auto timing = state.timing();
    const auto shift = to - from;
    const auto beats = timing.midiQuarterAtTime(to / rate) - timing.midiQuarterAtTime(from / rate);
    for (auto& lane : launcherPlayback->lanes)
    {
        if (lane.pending) lane.pending->boundary += shift;
        if (!lane.active) continue;
        auto& cell = *lane.active;
        if (auto* midi = std::get_if<MidiClip>(&cell.media)) midi->beat += beats;
        else
        {
            auto& clip = std::get<Clip>(cell.media);
            const auto phase = timing.quarterAtTime(from / rate) - timing.quarterAtTime(clip.start);
            cell.audioStart += shift;
            clip.start = cell.audioStart / rate;
            if (clip.loop && clip.loop->followsTempo())
            {
                const auto newPhase = timing.quarterAtTime(to / rate) - timing.quarterAtTime(clip.start);
                const auto offset = (phase - newPhase) * clip.loop->sourceSecondsPerBeat();
                clip.in += offset;
                clip.out += offset;
            }
        }
    }
}

int64_t Session::nextLauncherPlaybackBoundary(int64_t limit) const
{
    const auto timing = state.timing();
    for (const auto& lane : launcherPlayback->lanes)
    {
        if (lane.pending) limit = std::min(limit, lane.pending->boundary);
        if (lane.active) limit = std::min(limit, cellEnd(*lane.active, timing, rate));
    }
    return limit;
}

studio::LauncherMixSources Session::launcherMixSources(int frames)
{
    studio::LauncherMixSources result;
    const auto timing = state.timing();
    const auto horizon = frames + SessionDetail::recordingLookAhead(rate);
    for (const auto& lane : launcherPlayback->lanes)
    {
        if (!lane.active || lane.row < 0) continue;
        const auto row = static_cast<size_t>(lane.row);
        result.audio[row] = std::get_if<Clip>(&lane.active->media);
        result.midi[row] = std::get_if<MidiClip>(&lane.active->media);
        if (const auto* audio = result.audio[row])
            Mixer::prefetchClip(*audio, frame, frame + horizon, rate, timing);
    }
    return result;
}
