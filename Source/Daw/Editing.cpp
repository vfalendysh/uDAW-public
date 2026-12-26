#include "Session.h"
#include "RecordingInput.h"
#include "ClipAutomation.h"
#include "AudioTrim.h"
#include "CrossfadeTools.h"
#include "ClipGrouping.h"
#include "ClipEnvelope.h"
#include "EditLockChecks.h"
#include "Mixer.h"
#include "PluginHost.h"
#include "Drummer.h"
#include "SidechainRender.h"
#include <algorithm>
#include <bitset>
#include <cmath>
#include <limits>
#include <map>
#include <new>
#include <set>

namespace
{
constexpr double timeEpsilon = 0.000001;

bool validTrack(const Arrangement& project, int track)
{
    return juce::isPositiveAndBelow(track, static_cast<int>(project.tracks.size()));
}

Track* automationChannel(Arrangement& project, int row, AutomationParameter parameter, AutomationLaneMask visibility = 0)
{
    if (static_cast<size_t>(parameter) >= automationLaneCount || visibility > allAutomationLaneBits) return nullptr;
    if (row == Session::masterAutomationRow)
        return parameter <= AutomationParameter::balance && !(visibility & ~Session::masterAutomationBits)
            ? &project.master : nullptr;
    return validTrack(project, row) ? &project.tracks[static_cast<size_t>(row)] : nullptr;
}

bool validClipPlacement(const Arrangement& project, const Clip& clip)
{
    return validTrack(project, clip.track) && !project.tracks[static_cast<size_t>(clip.track)].frozen &&
           project.tracks[static_cast<size_t>(clip.track)].acceptsAudio() &&
           clip.validSourceBounds() && std::isfinite(clip.start) && clip.start >= 0 &&
           clip.end() <= Session::maxTime + timeEpsilon && clip.lane >= 0 && clip.lane <= Clip::maxTakeLane &&
           clip.validPlaybackSettings();
}

bool pushDropOverlaps(const Arrangement& project, std::vector<Clip>& clips, const std::vector<bool>& moving)
{
    std::map<std::pair<int, int>, std::vector<TimeRange>> spans;
    for (size_t i = 0; i < clips.size(); ++i)
        if (moving[i])
            spans[{clips[i].track, clips[i].lane}].push_back({clips[i].start, clips[i].end()});
    for (auto& [lane, ranges] : spans)
    {
        std::sort(ranges.begin(), ranges.end(), [](TimeRange a, TimeRange b) { return a.start < b.start; });
        std::vector<size_t> stationary;
        for (size_t i = 0; i < clips.size(); ++i)
            if (!moving[i] && clips[i].track == lane.first && clips[i].lane == lane.second)
                stationary.push_back(i);
        std::stable_sort(stationary.begin(), stationary.end(),
                         [&](size_t a, size_t b) { return clips[a].start < clips[b].start; });
        double pushedEnd = 0;
        for (const auto i : stationary)
        {
            auto& clip = clips[i];
            auto start = std::max(clip.start, pushedEnd);
            for (const auto range : ranges)
                if (start < range.end - timeEpsilon && start + clip.duration() > range.start + timeEpsilon)
                    start = range.end;
            if (start == clip.start)
                continue;
            if (studio::lockedClip(project, clip))
                return false;
            clip.start = start;
            pushedEnd = clip.end();
            if (pushedEnd > Session::maxTime + timeEpsilon)
                return false;
        }
    }
    return true;
}

TimeRange timelineRange(TimeRange value)
{
    if (!std::isfinite(value.start) || !std::isfinite(value.end))
        return {};
    value.start = std::clamp(value.start, 0.0, Session::maxTime);
    value.end = std::clamp(value.end, 0.0, Session::maxTime);
    return value.length() >= 0.001 ? value : TimeRange{};
}

struct GapClosure
{
    bool invalidatedFreeze = false, movedMidi = false, blocked = false;
};

GapClosure closeGaps(Arrangement& project, const std::vector<Clip>& removed, RippleMode mode,
                     std::span<const int> skip = {}, std::span<const MidiClip> removedMidi = {})
{
    if (mode == RippleMode::off)
        return {};

    // Merge intervals so deleting overlapping clips closes each gap once.
    std::map<int, std::vector<TimeRange>> gaps;
    for (const auto& clip : removed)
        if (clip.lane == 0)
            gaps[mode == RippleMode::allTracks ? -1 : clip.track].push_back({clip.start, clip.end()});
    const auto timing = project.timing();
    const auto midiRow = [&](const juce::Uuid& id) {
        return static_cast<int>(std::find_if(project.tracks.begin(), project.tracks.end(),
            [&](const auto& track) { return track.id == id; }) - project.tracks.begin());
    };
    for (const auto& clip : removedMidi)
        if (clip.takeLane == 0)
            gaps[mode == RippleMode::allTracks ? -1 : midiRow(clip.track)].push_back(
                {timing.timeAtQuarter(clip.beat), timing.timeAtQuarter(clip.end())});
    for (auto& [track, ranges] : gaps)
    {
        juce::ignoreUnused(track);
        std::sort(ranges.begin(), ranges.end(), [](TimeRange a, TimeRange b) { return a.start < b.start; });
        std::vector<TimeRange> merged;
        for (auto range : ranges)
            if (merged.empty() || range.start > merged.back().end)
                merged.push_back(range);
            else
                merged.back().end = std::max(merged.back().end, range.end);
        ranges.swap(merged);
    }

    const auto shiftAt = [](double start, const std::vector<TimeRange>& ranges) {
        double shift = 0;
        for (const auto range : ranges)
        {
            if (start < range.end - timeEpsilon)
                break;
            shift += range.length();
        }
        return shift;
    };
    GapClosure result;
    for (size_t i = 0; i < project.clips.size(); ++i)
    {
        auto& clip = project.clips[i];
        if (std::find(skip.begin(), skip.end(), static_cast<int>(i)) != skip.end() || clip.lane == Clip::frozenLane)
            continue;
        const auto found = gaps.find(mode == RippleMode::allTracks ? -1 : clip.track);
        if (found == gaps.end())
            continue;
        const auto shift = shiftAt(clip.start, found->second);
        if (shift > 0)
        {
            if (studio::lockedClip(project, clip)) return {.blocked = true};
            result.invalidatedFreeze |= std::exchange(project.tracks[static_cast<size_t>(clip.track)].frozen, false);
            clip.start = std::max(0.0, clip.start - shift);
        }
    }
    if (mode == RippleMode::allTracks || !removedMidi.empty())
    {
        for (auto& clip : project.midiClips)
        {
            const auto found = gaps.find(mode == RippleMode::allTracks ? -1 : midiRow(clip.track));
            if (found == gaps.end()) continue;
            const auto start = timing.timeAtQuarter(clip.beat);
            const auto shift = shiftAt(start, found->second);
            if (shift > 0)
            {
                if (studio::lockedClip(project, clip)) return {.blocked = true};
                clip.beat = timing.quarterAtTime(std::max(0.0, start - shift));
                result.movedMidi = true;
            }
        }
    }
    return result;
}

void discardInvalidFreeze(Arrangement& project)
{
    std::erase_if(project.clips, [&](const Clip& clip) {
        return clip.lane == Clip::frozenLane && !project.tracks[static_cast<size_t>(clip.track)].frozen;
    });
}
}

void Clip::normalizeFades()
{
    if (fadeIn <= fadeInOffset)
        fadeIn = fadeInOffset = 0;
    if (fadeOut <= fadeOutOffset)
        fadeOut = fadeOutOffset = 0;
}

juce::String Session::editTrackRange(TimeRange range, const std::vector<juce::Uuid>& selection, RangeEdit action,
                                    RangeClipboard* clipboard, double moveStart)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty())
        return "Stop recording before editing a range.";
    if (!range.valid() || !std::isfinite(range.start) || !std::isfinite(range.end) || range.start < 0 || range.end > maxTime)
        return "Select a valid track range.";

    std::set<int> tracks;
    for (size_t i = 0; i < state.tracks.size(); ++i)
        if (std::find(selection.begin(), selection.end(), state.tracks[i].id) != selection.end())
            tracks.insert(static_cast<int>(i));
    if (tracks.empty() || tracks.size() != selection.size())
        return "The selected tracks have changed.";

    const auto copying = action == RangeEdit::copy || action == RangeEdit::cut;
    const auto moving = action == RangeEdit::move;
    const auto shift = moveStart - range.start;
    if (moving && (!std::isfinite(moveStart) || moveStart < 0 || range.end + shift > maxTime))
        return "The moved range would extend beyond the timeline.";
    if (moving && std::abs(shift) <= timeEpsilon) return {};
    const auto changing = action != RangeEdit::copy;
    const auto keepMiddle = moving || action == RangeEdit::split || action == RangeEdit::trim || action == RangeEdit::silence;
    const auto keepOutside = action != RangeEdit::trim;
    const auto firstTrack = *tracks.begin();
    const auto timing = state.timing();
    const auto firstBeat = timing.quarterAtTime(range.start);
    const auto lastBeat = timing.quarterAtTime(range.end);
    const auto maxBeat = timing.quarterAtTime(maxTime);
    RangeClipboard copied;
    std::vector<Clip> audio;
    std::vector<MidiClip> midi;
    std::vector<Clip> movedAudio;
    std::vector<MidiClip> movedMidi;
    bool intersects = false;
    for (const auto& clip : state.clips)
    {
        if (!tracks.contains(clip.track) || clip.lane > 0 ||
            clip.end() <= range.start + timeEpsilon || clip.start >= range.end - timeEpsilon)
        {
            if (changing) audio.push_back(clip);
            continue;
        }
        if (state.tracks[static_cast<size_t>(clip.track)].frozen)
            return "Unfreeze the selected tracks before editing their clips.";
        if (changing && studio::lockedClip(state, clip)) return studio::unlockPositionMessage;
        intersects = true;
        const auto begin = std::max(clip.start, range.start);
        const auto end = std::min(clip.end(), range.end);
        if (copying)
        {
            auto part = clip.section(begin, end, timing);
            part.start -= range.start;
            part.track -= firstTrack;
            copied.audio.push_back(std::move(part));
        }
        if (changing)
        {
            if (keepOutside && begin > clip.start + timeEpsilon) audio.push_back(clip.section(clip.start, begin, timing));
            if (keepMiddle)
            {
                auto part = begin == clip.start && end == clip.end() ? clip : clip.section(begin, end, timing);
                if (action == RangeEdit::silence) part.muted = true;
                if (moving)
                {
                    part.start += shift;
                    movedAudio.push_back(std::move(part));
                }
                else audio.push_back(std::move(part));
            }
            if (keepOutside && end < clip.end() - timeEpsilon) audio.push_back(clip.section(end, clip.end(), timing));
        }
    }
    constexpr auto minimum = MidiPattern::minimumLength;
    for (const auto& clip : state.midiClips)
    {
        const auto row = std::find_if(state.tracks.begin(), state.tracks.end(),
                                     [&](const Track& track) { return track.id == clip.track; });
        const auto index = static_cast<int>(row - state.tracks.begin());
        const auto begin = std::max(clip.beat, firstBeat);
        const auto end = std::min(clip.end(), lastBeat);
        if (!tracks.contains(index) || clip.takeLane > 0 || end - begin < minimum)
        {
            if (changing) midi.push_back(clip);
            continue;
        }
        if (row->frozen)
            return "Unfreeze the selected tracks before editing their clips.";
        if (changing && studio::lockedClip(state, clip)) return studio::unlockPositionMessage;
        intersects = true;
        const auto add = [&](double from, double to, bool mutedPart, bool shiftPart = false) {
            if (to - from < minimum) return true;
            auto part = sliceMidiClip(clip, from, to, from, from == clip.beat);
            if (!part) return false;
            if (mutedPart) part->muted = true;
            if (shiftPart)
            {
                part->beat = timing.quarterAtTime(timing.timeAtQuarter(from) + shift);
                if (part->end() > maxBeat) return false;
                movedMidi.push_back(std::move(*part));
            }
            else midi.push_back(std::move(*part));
            return true;
        };
        if (copying)
        {
            auto part = sliceMidiClip(clip, begin, end, begin - firstBeat, false);
            if (!part) return "The MIDI range exceeds the event limit.";
            copied.midi.push_back({index - firstTrack, std::move(*part)});
        }
        if (changing && ((keepOutside && !add(clip.beat, begin, false)) ||
                         (keepMiddle && !add(begin, end, action == RangeEdit::silence, moving)) ||
                         (keepOutside && !add(end, clip.end(), false))))
            return "The MIDI range exceeds the event limit.";
    }
    if (!intersects)
        return "There are no clips in the selected range.";
    if (changing)
    {
        if (midi.size() + movedMidi.size() > 4096)
            return "The selected edit would exceed the MIDI clip limit.";
        audio.insert(audio.end(), std::make_move_iterator(movedAudio.begin()), std::make_move_iterator(movedAudio.end()));
        midi.insert(midi.end(), std::make_move_iterator(movedMidi.begin()), std::make_move_iterator(movedMidi.end()));
        if (audio != state.clips || midi != state.midiClips)
        {
            checkpoint();
            state.clips = std::move(audio);
            state.midiClips = std::move(midi);
            resetMixer();
        }
    }
    if (copying && clipboard) *clipboard = std::move(copied);
    return {};
}

juce::String Session::pasteTrackRange(RangeClipboard contents, int track, double start)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty())
        return "Stop recording before pasting clips.";
    if (contents.empty() || !validTrack(state, track) || !std::isfinite(start) || start < 0 || start > maxTime)
        return "Choose a destination track for the copied range.";
    std::map<juce::Uuid, juce::Uuid> groups;
    std::vector<studio::ClipAutomationTransfer> transfers;
    size_t audioItem = 0;
    for (auto& clip : contents.audio)
    {
        studio::assignCopiedClipGroup(clip, groups);
        clip.editLock = EditLock::none;
        clip.start += start;
        clip.track += track;
        if (!validClipPlacement(state, clip) || state.tracks[static_cast<size_t>(clip.track)].editLock != EditLock::none)
            return "The copied range needs compatible, editable destination tracks and enough timeline space.";
        if (followClipAutomation && audioItem < contents.audioAutomation.size())
        {
            const auto& original = contents.audioAutomation[audioItem];
            transfers.push_back({original.track, original.interval, clip.start - original.interval.start,
                                 false, true, state.tracks[static_cast<size_t>(clip.track)].id});
        }
        ++audioItem;
    }
    const auto timing = state.timing();
    const auto beat = timing.quarterAtTime(start);
    const auto end = timing.quarterAtTime(maxTime);
    size_t midiItem = 0;
    for (auto& item : contents.midi)
    {
        studio::assignCopiedClipGroup(item.clip, groups);
        item.clip.editLock = EditLock::none;
        item.clip.takeLane = 0;
        item.clip.patternLink = juce::Uuid::null();
        const auto destination = track + item.trackOffset;
        item.clip.beat += beat;
        if (!validTrack(state, destination) || !state.tracks[static_cast<size_t>(destination)].isMidi ||
            state.tracks[static_cast<size_t>(destination)].frozen ||
            state.tracks[static_cast<size_t>(destination)].editLock != EditLock::none || item.clip.end() > end)
            return "The copied range needs compatible, editable destination tracks and enough timeline space.";
        item.clip.track = state.tracks[static_cast<size_t>(destination)].id;
        if (followClipAutomation && midiItem < contents.midiAutomation.size())
        {
            const auto& original = contents.midiAutomation[midiItem];
            transfers.push_back({original.track, original.interval, item.clip.beat - original.interval.start,
                                 true, true, item.clip.track});
        }
        ++midiItem;
        item.clip.id = juce::Uuid();
    }
    if (state.midiClips.size() + contents.midi.size() > 4096)
        return "The selected edit would exceed the MIDI clip limit.";
    if (!preparePastedAudio(contents.audio))
        return "The copied audio is unavailable or exceeds the project's audio memory budget.";
    auto automation = studio::stageClipAutomation(state, transfers);
    if (!automation) return "The copied automation would exceed the lane point limit.";
    checkpoint();
    automationFollowNotice |= studio::applyClipAutomation(state, std::move(*automation));
    state.clips.insert(state.clips.end(), std::make_move_iterator(contents.audio.begin()),
                       std::make_move_iterator(contents.audio.end()));
    for (auto& item : contents.midi) state.midiClips.push_back(std::move(item.clip));
    resetMixer();
    return {};
}

void Clip::rememberAudioBeforeEdit()
{
    if (!offlineFx)
        offlineFx = std::make_shared<const OfflineFxTake>(OfflineFxTake{*this, {}, {}});
    else if (!offlineFx->chain.empty() && !offlineFx->beforeEdit)
    {
        auto retained = std::make_shared<OfflineFxTake>(*offlineFx);
        retained->beforeEdit = source;
        offlineFx = std::move(retained);
    }
}

bool Clip::hasEditableOfflineChain() const
{
    // Older projects can contain a baked pitch or spectral edit with the original chain still attached.
    return offlineFx && !offlineFx->chain.empty() && !offlineFx->beforeEdit && source &&
        !(hasProcessHistory() && processHistory->original->id != source->id) &&
        !(source->name.endsWith(" (Pitch Corrected)") || source->name.endsWith(" (Spectral repair)"));
}

Clip Clip::section(double begin, double finish, TempoMap timing) const
{
    auto result = *this;
    result.start = begin;
    if (result.compSource) result.compSource->offset += begin - start;
    result.gainEnvelope = studio::offsetClipEnvelope(gainEnvelope, begin - start);
    result.in = loop && loop->followsTempo() ? sourceTime(begin - start, timing) - loop->begin : in + (begin - start);
    result.out = result.in + finish - begin;
    result.fadeInOffset += std::max(0.0, begin - start);
    result.fadeOutOffset += std::max(0.0, end() - finish);
    result.normalizeFades();
    return result;
}

bool Session::editableClip(int index, bool changesPosition) const
{
    return juce::isPositiveAndBelow(index, static_cast<int>(state.clips.size())) &&
           !state.tracks[static_cast<size_t>(state.clips[static_cast<size_t>(index)].track)].frozen &&
           !studio::lockedClip(state, state.clips[static_cast<size_t>(index)], changesPosition);
}

bool Session::setClipEditLocks(const std::vector<int>& audio, const std::vector<juce::Uuid>& midi, EditLock lock)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || std::any_of(audio.begin(), audio.end(), [&](int index) {
            return !juce::isPositiveAndBelow(index, static_cast<int>(state.clips.size()));
        })) return false;
    std::vector<MidiClip*> matched;
    for (const auto& id : midi)
    {
        auto clip = std::find_if(state.midiClips.begin(), state.midiClips.end(), [&](const auto& item) { return item.id == id; });
        if (clip == state.midiClips.end()) return false;
        matched.push_back(&*clip);
    }
    if (std::none_of(audio.begin(), audio.end(), [&](int index) { return state.clips[static_cast<size_t>(index)].editLock != lock; }) &&
        std::none_of(matched.begin(), matched.end(), [&](const auto* clip) { return clip->editLock != lock; })) return false;
    checkpoint();
    for (const auto index : audio) state.clips[static_cast<size_t>(index)].editLock = lock;
    for (auto* clip : matched) clip->editLock = lock;
    return true;
}

std::vector<int> Session::linkedAudioClips(const Arrangement& project, int index, bool aligned)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size()))) return {};
    const auto& clip = project.clips[static_cast<size_t>(index)];
    const auto group = project.tracks[static_cast<size_t>(clip.track)].editGroup;
    std::vector<int> result {index};
    if (group.isNull()) return result;
    for (int i = 0; i < static_cast<int>(project.clips.size()); ++i)
    {
        const auto& other = project.clips[static_cast<size_t>(i)];
        if (other.track == clip.track || other.lane != clip.lane ||
            project.tracks[static_cast<size_t>(other.track)].editGroup != group)
            continue;
        const auto inRange = aligned ? std::abs(other.start - clip.start) < timeEpsilon &&
                                       std::abs(other.end() - clip.end()) < timeEpsilon
                                     : other.start < clip.end() && other.end() > clip.start;
        if (inRange) result.push_back(i);
    }
    return result;
}

bool Session::setLinkedTracks(const juce::Uuid& anchor, const std::vector<juce::Uuid>& members, uint64_t expectedRevision)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision) return false;
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) {
        return item.id == anchor && item.acceptsAudio();
    });
    if (track == state.tracks.end()) return false;
    const std::set<juce::Uuid> selected(members.begin(), members.end());
    for (const auto& id : selected)
        if (std::none_of(state.tracks.begin(), state.tracks.end(), [&](const Track& item) {
            return item.id == id && item.acceptsAudio();
        }))
            return false;
    const auto previous = track->editGroup;
    const auto target = selected.size() < 2 ? juce::Uuid::null() : previous.isNull() ? juce::Uuid{} : previous;
    std::vector<juce::Uuid> updated;
    std::map<juce::Uuid, int> counts;
    for (const auto& item : state.tracks)
    {
        const auto group = selected.contains(item.id) ? target :
            (!previous.isNull() && item.editGroup == previous ? juce::Uuid::null() : item.editGroup);
        updated.push_back(group);
        if (!group.isNull()) ++counts[group];
    }
    bool changed = false;
    for (size_t i = 0; i < updated.size(); ++i)
    {
        if (!updated[i].isNull() && counts[updated[i]] == 1) updated[i] = juce::Uuid::null();
        changed |= updated[i] != state.tracks[i].editGroup;
    }
    if (!changed) return true;
    checkpoint();
    for (size_t i = 0; i < updated.size(); ++i) state.tracks[i].editGroup = updated[i];
    return true;
}

bool Session::editClips(const std::vector<std::pair<int, Clip>>& edits, bool undoable)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || edits.empty())
        return false;
    bool changed = false;
    for (const auto& [index, clip] : edits)
    {
        if (!editableClip(index) || !validClipPlacement(state, clip))
            return false;
        const auto& previous = state.clips[static_cast<size_t>(index)];
        if (studio::changesPlacement(previous, clip) &&
            (studio::lockedClip(state, previous) || studio::lockedClip(state, clip))) return false;
        changed |= clip != previous;
    }
    if (!changed)
        return false;
    std::vector<studio::ClipAutomationTransfer> transfers;
    if (followClipAutomation)
        for (const auto& [index, clip] : edits)
            transfers.push_back(studio::audioAutomationTransfer(state, state.clips[static_cast<size_t>(index)], clip));
    auto automation = studio::stageClipAutomation(state, transfers);
    if (!automation) return false;
    checkpoint(undoable);
    automationFollowNotice |= studio::applyClipAutomation(state, std::move(*automation));
    for (const auto& [index, clip] : edits)
    {
        auto updated = clip;
        updated.editLock = state.clips[static_cast<size_t>(index)].editLock;
        updated.normalizeFades();
        state.clips[static_cast<size_t>(index)] = std::move(updated);
    }
    return true;
}

bool Session::healAudioClips(int first, int second, int& merged)
{
    const std::scoped_lock guard(mutex);
    if (first == second || !takes.empty() || !editableClip(first, true) || !editableClip(second, true))
        return false;
    const auto& a = state.clips[static_cast<size_t>(first)];
    const auto& b = state.clips[static_cast<size_t>(second)];
    auto restored = studio::healAudio(a.start <= b.start ? a : b, a.start <= b.start ? b : a, state.timing());
    if (!restored) return false;
    merged = std::min(first, second);
    checkpoint();
    state.clips[static_cast<size_t>(merged)] = std::move(*restored);
    state.clips.erase(state.clips.begin() + std::max(first, second));
    return true;
}

bool Session::applyClipDrop(const std::vector<std::pair<int, Clip>>& edits, ClipDropAction action, int target,
                            double timeAdjustment, uint64_t expectedRevision, bool autoCrossfade)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || edits.empty())
        return false;
    auto updated = state.clips;
    std::vector<bool> moving(updated.size());
    for (const auto& [index, clip] : edits)
    {
        if (!editableClip(index, true) || moving[static_cast<size_t>(index)])
            return false;
        auto replacement = clip;
        replacement.start += timeAdjustment;
        if (!validClipPlacement(state, replacement) || studio::lockedClip(state, replacement))
            return false;
        replacement.normalizeFades();
        moving[static_cast<size_t>(index)] = true;
        updated[static_cast<size_t>(index)] = std::move(replacement);
    }
    if (action != ClipDropAction::keepOverlap && (!editableClip(target, true) || moving[static_cast<size_t>(target)]))
        return false;
    if ((action == ClipDropAction::push || action == ClipDropAction::insertAfter) && !pushDropOverlaps(state, updated, moving))
        return false;
    if (autoCrossfade && action == ClipDropAction::keepOverlap && edits.size() == 1 &&
        editableClip(target) && !moving[static_cast<size_t>(target)])
    {
        auto* left = &updated[static_cast<size_t>(edits.front().first)];
        auto* right = &updated[static_cast<size_t>(target)];
        if (left->start > right->start) std::swap(left, right);
        studio::makeCrossfade(*left, *right);
    }
    std::vector<studio::ClipAutomationTransfer> transfers;
    if (followClipAutomation)
        for (const auto& [index, clip] : edits)
        {
            const auto row = static_cast<size_t>(index);
            transfers.push_back(studio::audioAutomationTransfer(state, state.clips[row], updated[row]));
        }
    auto automation = studio::stageClipAutomation(state, transfers);
    if (!automation) return false;
    if (action == ClipDropAction::replace)
        updated.erase(updated.begin() + target);
    if (updated == state.clips)
        return false;
    checkpoint();
    automationFollowNotice |= studio::applyClipAutomation(state, std::move(*automation));
    state.clips.swap(updated);
    return true;
}

bool Session::removeClips(const std::vector<int>& indices, RippleMode mode)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || indices.empty() ||
        std::any_of(indices.begin(), indices.end(), [this](int index) { return !editableClip(index, true); }))
        return false;
    const std::set<int, std::greater<>> ordered(indices.begin(), indices.end());
    std::vector<Clip> removed;
    for (const auto index : ordered)
        removed.push_back(state.clips[static_cast<size_t>(index)]);
    const auto erase = [&](auto& clips) {
        for (const auto index : ordered) clips.erase(clips.begin() + index);
    };
    GapClosure closed;
    if (mode == RippleMode::off)
    {
        checkpoint();
        erase(state.clips);
    }
    else
    {
        auto edited = state;
        erase(edited.clips);
        closed = closeGaps(edited, removed, mode);
        if (closed.blocked) return false;
        if (closed.invalidatedFreeze) discardInvalidFreeze(edited);
        checkpoint();
        state.clips = std::move(edited.clips);
        if (closed.invalidatedFreeze) state.tracks = std::move(edited.tracks);
        if (closed.movedMidi) state.midiClips = std::move(edited.midiClips);
    }
    mixer->reset();
    if (closed.movedMidi)
        resetPlugins();
    return true;
}

bool Session::editMixedClips(const std::vector<std::pair<int, Clip>>& audio, const std::vector<MidiClip>& midi,
                             MixedClipEdit action, uint64_t revision, RippleMode ripple)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != revision || audio.empty() || midi.empty()) return false;
    const bool position = action != MixedClipEdit::mute;
    const auto maximum = state.timing().quarterAtTime(maxTime);
    auto edited = state;
    std::set<int, std::greater<>> audioRows;
    std::set<juce::Uuid> midiIds;
    std::vector<Clip> removedAudio;
    std::vector<MidiClip> removedMidi;
    std::vector<studio::ClipAutomationTransfer> transfers;
    for (const auto& [index, clip] : audio)
    {
        if (!editableClip(index, position) || !audioRows.insert(index).second) return false;
        auto& target = edited.clips[static_cast<size_t>(index)];
        if (action == MixedClipEdit::move)
        {
            if (!std::isfinite(clip.start) || clip.start < 0 || clip.start + target.duration() > maxTime) return false;
            if (followClipAutomation) transfers.push_back(studio::audioAutomationTransfer(state, target, clip));
            target.start = clip.start;
        }
        else if (action == MixedClipEdit::mute) target.muted = clip.muted;
        else removedAudio.push_back(target);
    }
    for (const auto& clip : midi)
    {
        const auto target = std::find_if(edited.midiClips.begin(), edited.midiClips.end(), [&](const auto& item) {
            return item.id == clip.id;
        });
        if (target == edited.midiClips.end() || !midiIds.insert(clip.id).second || studio::lockedClip(state, *target, position))
            return false;
        if (action == MixedClipEdit::move)
        {
            if (!std::isfinite(clip.beat) || clip.beat < 0 || clip.beat + target->length > maximum) return false;
            if (followClipAutomation) transfers.push_back(studio::midiAutomationTransfer(*target, clip));
            target->beat = clip.beat;
        }
        else if (action == MixedClipEdit::mute) target->muted = clip.muted;
        else removedMidi.push_back(*target);
    }
    GapClosure closed;
    if (action == MixedClipEdit::remove)
    {
        for (const auto index : audioRows) edited.clips.erase(edited.clips.begin() + index);
        std::erase_if(edited.midiClips, [&](const auto& clip) { return midiIds.contains(clip.id); });
        closed = closeGaps(edited, removedAudio, ripple, {}, removedMidi);
        if (closed.blocked) return false;
        if (closed.invalidatedFreeze) discardInvalidFreeze(edited);
    }
    if (edited.clips == state.clips && edited.midiClips == state.midiClips) return false;
    auto automation = studio::stageClipAutomation(state, transfers);
    if (!automation) return false;
    checkpoint();
    automationFollowNotice |= studio::applyClipAutomation(state, std::move(*automation));
    state.clips = std::move(edited.clips);
    state.midiClips = std::move(edited.midiClips);
    if (closed.invalidatedFreeze) state.tracks = std::move(edited.tracks);
    if (action == MixedClipEdit::remove) mixer->reset();
    else mixer->resetMidi();
    resetPlugins();
    return true;
}

bool Session::removeSilence(int index, const std::vector<TimeRange>& keep, uint64_t expectedRevision, int& first)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || expectedRevision != state.revision || !editableClip(index, true) || keep.size() > 4096)
        return false;
    const auto original = state.clips[static_cast<size_t>(index)];
    std::vector<Clip> parts;
    parts.reserve(keep.size());
    double previous = 0;
    for (auto range : keep)
    {
        if (!range.valid() || !std::isfinite(range.start) || !std::isfinite(range.end) ||
            range.start < previous || range.end > original.duration() + timeEpsilon)
            return false;
        auto part = original.section(original.start + range.start, std::min(original.end(), original.start + range.end), state.timing());
        const auto edgeFade = std::min(0.003, part.duration() * 0.25);
        if (range.start > timeEpsilon && part.fadeIn == 0) part.fadeIn = edgeFade;
        if (range.end < original.duration() - timeEpsilon && part.fadeOut == 0) part.fadeOut = edgeFade;
        part.normalizeFades();
        if (!validClipPlacement(state, part)) return false;
        parts.push_back(std::move(part));
        previous = range.end;
    }
    if (parts.size() == 1 && parts.front() == original) return false;
    state.clips.reserve(state.clips.size() + parts.size());
    checkpoint();
    const auto insertion = state.clips.erase(state.clips.begin() + index);
    state.clips.insert(insertion, std::make_move_iterator(parts.begin()), std::make_move_iterator(parts.end()));
    first = parts.empty() ? -1 : index;
    return true;
}

bool Session::addProcessedTake(int clipIndex, TimeRange selection, std::shared_ptr<const AudioSource> rendered,
                               uint64_t expectedRevision, int& index, std::shared_ptr<const OfflineFxTake> effects)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || !editableClip(clipIndex, true) || !rendered || !selection.valid())
        return false;
    const auto& original = state.clips[static_cast<size_t>(clipIndex)];
    if (selection.start < original.start - timeEpsilon || selection.end > original.end() + timeEpsilon ||
        rendered->duration() + timeEpsilon < selection.length())
        return false;
    std::bitset<Clip::maxTakeLane + 1> occupied;
    for (const auto& clip : state.clips)
        if (clip.track == original.track && clip.lane > 0 && clip.start < selection.end && clip.end() > selection.start)
            occupied.set(static_cast<size_t>(clip.lane));
    int lane = 1;
    while (lane <= Clip::maxTakeLane && occupied.test(static_cast<size_t>(lane))) ++lane;
    if (lane > Clip::maxTakeLane) return false;
    Clip created {std::move(rendered), selection.start, 0, selection.length(), 1, false, original.track};
    created.lane = lane;
    created.offlineFx = std::move(effects);
    if (!validClipPlacement(state, created)) return false;
    std::vector<Clip> assets {std::move(created)};
    if (!preparePastedAudio(assets)) return false;
    state.clips.reserve(state.clips.size() + 1);
    checkpoint();
    index = static_cast<int>(state.clips.size());
    state.clips.push_back(std::move(assets.front()));
    return true;
}

bool Session::replaceProcessedTake(int index, std::shared_ptr<const AudioSource> rendered, uint64_t expectedRevision,
                                   std::shared_ptr<const OfflineFxTake> effects)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || !editableClip(index) || !rendered || !effects) return false;
    auto updated = state.clips[static_cast<size_t>(index)];
    if (!updated.offlineFx || (!updated.loop && rendered->duration() + timeEpsilon < updated.out)) return false;
    updated.source = std::move(rendered);
    if (!updated.hasProcessHistory()) updated.processHistory.reset();
    if (!updated.loop) updated.out = std::min(updated.out, updated.source->duration());
    if (updated.syncPoint && *updated.syncPoint > updated.source->duration()) updated.syncPoint.reset();
    updated.offlineFx = std::move(effects);
    std::vector<Clip> assets {std::move(updated)};
    if (!preparePastedAudio(assets)) return false;
    checkpoint();
    state.clips[static_cast<size_t>(index)] = std::move(assets.front());
    return true;
}

bool Session::rippleTrim(int index, const Clip& replacement, RippleMode mode, std::optional<uint64_t> expectedRevision)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !editableClip(index) || (expectedRevision && *expectedRevision != state.revision))
        return false;
    const auto original = state.clips[static_cast<size_t>(index)];
    if (replacement.source != original.source || replacement.track != original.track || replacement.lane != original.lane ||
        replacement == original || !validClipPlacement(state, replacement))
        return false;
    const auto linked = linkedAudioClips(state, index, true);
    std::vector<Clip> updated, gaps;
    updated.reserve(linked.size());
    for (const auto i : linked)
    {
        const auto& old = state.clips[static_cast<size_t>(i)];
        auto clip = i == index ? replacement : old;
        if (i != index)
        {
            const auto begin = old.start + (replacement.start - original.start);
            const auto duration = old.duration() + (replacement.duration() - original.duration());
            if ((original.loop && original.loop->followsTempo()) || (old.loop && old.loop->followsTempo()))
                clip = old.section(begin, begin + duration, state.timing());
            else
            {
                clip.start = begin;
                clip.in += replacement.in - original.in;
                clip.out += replacement.out - original.out;
                clip.gainEnvelope = studio::offsetClipEnvelope(clip.gainEnvelope, begin - old.start);
            }
        }
        if (!validClipPlacement(state, clip) ||
            (studio::changesPlacement(old, clip) && studio::lockedClip(state, old))) return false;
        clip.normalizeFades();
        if (mode != RippleMode::off && clip.duration() < old.duration() && clip.lane == 0)
        {
            gaps.push_back(old.section(old.start + clip.duration(), old.end(), state.timing()));
            clip.start = old.start;
        }
        updated.push_back(std::move(clip));
    }
    GapClosure closed;
    if (gaps.empty()) checkpoint();
    else
    {
        auto edited = state;
        closed = closeGaps(edited, gaps, mode, linked);
        if (closed.blocked) return false;
        checkpoint();
        state.clips = std::move(edited.clips);
        if (closed.invalidatedFreeze) state.tracks = std::move(edited.tracks);
        if (closed.movedMidi) state.midiClips = std::move(edited.midiClips);
    }
    for (size_t i = 0; i < linked.size(); ++i) state.clips[static_cast<size_t>(linked[i])] = std::move(updated[i]);
    if (closed.invalidatedFreeze)
        discardInvalidFreeze(state);
    if (closed.movedMidi)
    {
        mixer->resetMidi();
        resetPlugins();
    }
    return true;
}

bool Session::crossfade(int first, int second)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || first == second || !editableClip(first) || !editableClip(second))
        return false;
    auto* a = &state.clips[static_cast<size_t>(first)];
    auto* b = &state.clips[static_cast<size_t>(second)];
    if (a->start > b->start)
        std::swap(a, b);
    auto left = *a, right = *b;
    if (!studio::makeCrossfade(left, right)) return false;
    checkpoint();
    *a = std::move(left);
    *b = std::move(right);
    return true;
}

void Session::setRange(TimeRange value)
{
    const std::scoped_lock guard(mutex);
    value = timelineRange(value);
    if (takes.empty() && value != state.range)
    {
        checkpoint();
        state.range = value;
    }
}

void Session::setLoopEnabled(bool value)
{
    const std::scoped_lock guard(mutex);
    if (takes.empty()) loop = value;
}

void Session::setPunchEnabled(bool value)
{
    const std::scoped_lock guard(mutex);
    if (takes.empty()) punch = value;
}

bool Session::loopEnabled() const { const std::scoped_lock guard(mutex); return loop; }
bool Session::punchEnabled() const { const std::scoped_lock guard(mutex); return punch; }

void Session::setMarker(TimelineMarker marker, int index)
{
    marker.name = marker.name.trim().substring(0, 96);
    if (marker.name.isEmpty() || !std::isfinite(marker.time) || marker.time < 0 || marker.time > maxTime ||
        (marker.end && (!std::isfinite(*marker.end) || *marker.end <= marker.time || *marker.end > maxTime)))
        return;
    const std::scoped_lock guard(mutex);
    if (!takes.empty())
        return;
    if (juce::isPositiveAndBelow(index, static_cast<int>(state.markers.size())))
    {
        if (state.markers[static_cast<size_t>(index)] == marker)
            return;
        checkpoint();
        state.markers[static_cast<size_t>(index)] = std::move(marker);
    }
    else if (index == -1 && state.markers.size() < 256)
    {
        checkpoint();
        state.markers.push_back(std::move(marker));
    }
}

void Session::removeMarker(int index)
{
    const std::scoped_lock guard(mutex);
    if (takes.empty() && juce::isPositiveAndBelow(index, static_cast<int>(state.markers.size())))
    {
        checkpoint();
        state.markers.erase(state.markers.begin() + index);
    }
}

Envelope Session::masterAutomationPoints(AutomationParameter parameter) const
{
    const std::scoped_lock guard(mutex);
    const auto index = static_cast<size_t>(parameter);
    return index <= static_cast<size_t>(AutomationParameter::balance) ? state.master.automation[index] : Envelope{};
}

bool Session::editAutomation(int track, AutomationParameter parameter, double time, float value, double previousTime, bool undoable)
{
    const auto lane = static_cast<size_t>(parameter);
    if (lane >= automationFields.size() || !std::isfinite(time) || time < 0 || time > maxTime ||
        !std::isfinite(value))
        return false;
    value = std::clamp(value, automationFields[lane].low, automationFields[lane].high);
    const std::scoped_lock guard(mutex);
    auto* channel = automationChannel(state, track, parameter);
    if (!takes.empty() || !channel || (parameter >= AutomationParameter::tone && channel->frozen)) return false;
    auto& current = channel->automation[lane];
    auto edited = current;
    const auto eraseAt = [&](double t) { std::erase_if(edited, [=](const AutomationPoint& point) { return std::abs(point.time - t) < timeEpsilon; }); };
    if (previousTime >= 0) eraseAt(previousTime);
    eraseAt(time);
    if (edited.size() >= 1024)
        return false;
    const auto insert = std::lower_bound(edited.begin(), edited.end(), time, [](const auto& point, double t) { return point.time < t; });
    edited.insert(insert, {time, value});
    if (edited == current)
        return false;
    checkpoint(undoable);
    current.swap(edited);
    return true;
}

bool Session::addAutomationLane(int track, AutomationParameter parameter, AutomationLaneMask legacyVisibility)
{
    const std::scoped_lock guard(mutex);
    auto* target = automationChannel(state, track, parameter, legacyVisibility);
    if (!takes.empty() || !target) return false;
    auto& channel = *target;
    const auto bit = automationLaneBit(parameter);
    if ((channel.existingAutomationLanes(legacyVisibility) & bit) != 0 ||
        (channel.frozen && parameter >= AutomationParameter::tone))
        return false;
    checkpoint();
    channel.automationVisibility = channel.automationVisibility.value_or(legacyVisibility) | bit;
    return true;
}

bool Session::setAutomationVisibility(int track, AutomationLaneMask visible, AutomationLaneMask legacyVisibility)
{
    const std::scoped_lock guard(mutex);
    auto* target = automationChannel(state, track, AutomationParameter::gain, visible | legacyVisibility);
    if (!takes.empty() || !target) return false;
    auto& channel = *target;
    const auto previous = channel.automationVisibility.value_or(legacyVisibility);
    if (previous == visible || (visible & ~channel.existingAutomationLanes(legacyVisibility)) != 0)
        return false;
    checkpoint();
    channel.hiddenAutomationLanes = (channel.hiddenAutomationLanes | previous) & ~visible;
    channel.automationVisibility = visible;
    return true;
}

bool Session::setAutomationLaneSettings(int track, AutomationParameter parameter, AutomationLaneSettings settings, bool undoable)
{
    const auto lane = static_cast<size_t>(parameter);
    const std::scoped_lock guard(mutex);
    auto* target = automationChannel(state, track, parameter);
    if (!takes.empty() || !target ||
        settings.height < AutomationLaneSettings::minimumHeight || settings.height > AutomationLaneSettings::maximumHeight ||
        settings.shape < AutomationShape::linear || settings.shape > AutomationShape::smooth)
        return false;
    auto& channel = *target;
    auto& current = channel.automationLanes[lane];
    if (current == settings || (channel.frozen && parameter >= AutomationParameter::tone &&
                                 (current.bypassed != settings.bypassed || current.shape != settings.shape)))
        return false;
    checkpoint(undoable);
    current = settings;
    return true;
}

bool Session::setAllAutomationVisible(std::span<const AutomationLaneMask> visible, bool show)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || visible.size() != state.tracks.size()) return false;
    bool changed = false;
    const auto begin = [&] {
        if (!changed) checkpoint();
        changed = true;
    };
    for (size_t row = 0; row <= state.tracks.size(); ++row)
    {
        const auto master = row == state.tracks.size();
        auto& track = master ? state.master : state.tracks[row];
        const auto legacy = master ? 0u : visible[row];
        const auto previous = track.automationVisibility.value_or(legacy);
        const auto allowed = master ? masterAutomationBits : allAutomationLaneBits;
        const auto next = show ? track.existingAutomationLanes(legacy) & allowed : 0u;
        if (next != previous)
        {
            begin();
            track.hiddenAutomationLanes = (track.hiddenAutomationLanes | previous) & ~next;
            track.automationVisibility = next;
        }
        if (master) break;
        for (int insert = -1; insert < static_cast<int>(track.plugins.size()); ++insert)
            if (auto* slot = pluginAutomationSlot(track, insert))
                for (auto& lane : slot->timelineLanes)
                    if (lane.visible != show)
                    {
                        begin();
                        lane.visible = show;
                    }
    }
    return changed;
}

bool Session::setAutomationLanesCompact(std::span<const AutomationLaneMask> visible, bool compact)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || visible.size() != state.tracks.size()) return false;
    bool changed = false;
    for (size_t row = 0; row <= state.tracks.size(); ++row)
    {
        const auto master = row == state.tracks.size();
        auto& track = master ? state.master : state.tracks[row];
        const auto mask = track.automationVisibility.value_or(master ? 0u : visible[row]);
        for (size_t lane = 0; lane < automationLaneCount; ++lane)
        {
            auto& settings = track.automationLanes[lane];
            if ((mask & (1u << lane)) == 0 || settings.compact == compact) continue;
            if (!changed) checkpoint();
            changed = true;
            settings.compact = compact;
        }
        if (master) break;
        for (int insert = -1; insert < static_cast<int>(track.plugins.size()); ++insert)
            if (auto* slot = pluginAutomationSlot(track, insert))
                for (auto& lane : slot->timelineLanes)
                    if (lane.visible && lane.compact != compact)
                    {
                        if (!changed) checkpoint();
                        changed = true;
                        lane.compact = compact;
                    }
    }
    return changed;
}

bool Session::removeAutomationLane(int track, AutomationParameter parameter, AutomationLaneMask visible)
{
    const auto lane = static_cast<size_t>(parameter);
    const std::scoped_lock guard(mutex);
    auto* target = automationChannel(state, track, parameter, visible);
    if (!takes.empty() || !target) return false;
    auto& channel = *target;
    const auto bit = automationLaneBit(parameter);
    if ((channel.existingAutomationLanes(visible) & bit) == 0 ||
        (channel.frozen && parameter >= AutomationParameter::tone))
        return false;
    checkpoint();
    channel.automation[lane].clear();
    if (parameter == AutomationParameter::gain) channel.mix.gainAutomationReference = 1;
    channel.automationLanes[lane] = {};
    channel.hiddenAutomationLanes &= ~bit;
    channel.automationVisibility = channel.automationVisibility.value_or(visible) & ~bit;
    return true;
}

void Session::setFaderWrite(bool enabled)
{
    const std::scoped_lock guard(mutex);
    faderWrite = enabled;
    lastFaderWrite.reset();
}

bool Session::faderWriteEnabled() const
{
    const std::scoped_lock guard(mutex);
    return faderWrite;
}

bool Session::writeFader(int index, float gain, bool newGesture, std::optional<AutomationLaneMask> visible)
{
    const std::scoped_lock guard(mutex);
    if (!faderWrite || !playing || !takes.empty() || !validTrack(state, index) || !std::isfinite(gain))
        return false;
    auto& track = state.tracks[static_cast<size_t>(index)];
    auto& current = track.automation[static_cast<size_t>(AutomationParameter::gain)];
    auto edited = current;
    const auto time = std::clamp(std::round(frame * 50.0 / rate) / 50, 0.0, maxTime);
    const auto continuous = !newGesture && lastFaderWrite && lastFaderWrite->track == track.id &&
                            lastFaderWrite->revision == state.revision && lastFaderWrite->time <= time;
    const auto at = [&](double position) {
        return std::lower_bound(edited.begin(), edited.end(), position,
            [](const AutomationPoint& point, double t) { return point.time < t; });
    };
    if (continuous)
    {
        auto first = at(lastFaderWrite->time);
        if (first != edited.end() && first->time == lastFaderWrite->time && time > first->time) ++first;
        auto last = at(time);
        if (last != edited.end() && last->time == time) ++last;
        edited.erase(first, last);
    }
    else if (time > 0)
    {
        const auto anchorTime = std::max(0.0, time - 0.01);
        const auto point = at(anchorTime);
        if (edited.empty() || point == edited.end() || point->time != anchorTime)
        {
            const auto anchor = edited.empty() ? automationBaseline(track.mix, AutomationParameter::gain) : point == edited.begin() ? point->value :
                point == edited.end() ? edited.back().value :
                juce::jmap(automationFraction(static_cast<float>((anchorTime - std::prev(point)->time) / (point->time - std::prev(point)->time)),
                               track.automationLanes[static_cast<size_t>(AutomationParameter::gain)].shape),
                           std::prev(point)->value, point->value);
            edited.insert(point, {anchorTime, anchor});
        }
    }
    const auto insert = at(time);
    const auto value = std::clamp(gain, 0.0f, 2.0f);
    if (insert != edited.end() && insert->time == time)
        insert->value = value;
    else
        edited.insert(insert, {time, value});
    if (edited.size() > 1024)
        return true;
    if (current != edited || (visible && track.automationVisibility != visible))
    {
        checkpoint(!continuous);
        current.swap(edited);
        if (visible)
        {
            track.automationVisibility = visible;
            track.hiddenAutomationLanes &= ~*visible;
        }
    }
    lastFaderWrite = FaderWritePoint {track.id, time, state.revision};
    return true;
}

bool Session::removeAutomation(int track, AutomationParameter parameter, double time)
{
    const std::scoped_lock guard(mutex);
    auto* channel = automationChannel(state, track, parameter);
    if (!takes.empty() || !channel || (parameter >= AutomationParameter::tone && channel->frozen)) return false;
    auto& lane = channel->automation[static_cast<size_t>(parameter)];
    const auto point = std::find_if(lane.begin(), lane.end(), [=](const AutomationPoint& entry) { return entry.time == time; });
    if (point == lane.end())
        return false;
    checkpoint();
    lane.erase(point);
    return true;
}

bool Session::compTake(int index, TimeRange selection)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !editableClip(index, true))
        return false;
    auto clip = state.clips[static_cast<size_t>(index)];
    if (clip.lane <= 0)
        return false;
    if (selection.valid())
    {
        selection.start = std::max(selection.start, clip.start);
        selection.end = std::min(selection.end, clip.end());
        if (!selection.valid())
            return false;
        clip = clip.section(selection.start, selection.end, state.timing());
    }
    auto result = state.clips;
    const auto replacesLocked = [&](const Clip& segment) {
        return std::any_of(state.clips.begin(), state.clips.end(), [&](const auto& existing) {
            return existing.track == segment.track && existing.lane == 0 && existing.start < segment.end() &&
                   existing.end() > segment.start && studio::lockedClip(state, existing);
        });
    };
    if (replacesLocked(clip)) return false;
    auto promoted = std::set<int>{clip.track};
    for (const auto i : linkedAudioClips(state, index, false))
    {
        const auto& peer = state.clips[static_cast<size_t>(i)];
        if (i == index || peer.start > clip.start + timeEpsilon || peer.end() < clip.end() - timeEpsilon ||
            promoted.contains(peer.track))
            continue;
        if (!editableClip(i, true)) return false;
        promoted.insert(peer.track);
        auto section = peer.section(std::max(peer.start, clip.start), std::min(peer.end(), clip.end()), state.timing());
        if (replacesLocked(section)) return false;
        replaceComp(result, std::move(section), state.timing());
    }
    replaceComp(result, std::move(clip), state.timing());
    checkpoint();
    state.clips.swap(result);
    auditionTrack = -1;
    mixer->setAudition(-1, 0);
    mixer->reset();
    return true;
}

void Session::replaceComp(std::vector<Clip>& clips, Clip clip, TempoMap timing)
{
    if (clip.lane > 0)
        clip.compSource = CompSource{clip.source->id, clip.lane, clip.in};
    clip.lane = 0;
    clip.starred = false;
    clip.muted = false;
    std::vector<Clip> result;
    result.reserve(clips.size() + 2);
    for (const auto& old : clips)
    {
        if (old.track != clip.track || old.lane != 0 || old.end() <= clip.start || old.start >= clip.end())
            result.push_back(old);
        else
        {
            if (old.start < clip.start) result.push_back(old.section(old.start, clip.start, timing));
            if (old.end() > clip.end()) result.push_back(old.section(clip.end(), old.end(), timing));
        }
    }
    result.push_back(std::move(clip));
    clips.swap(result);
}

void Session::auditionTake(int track, int lane)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty())
        return;
    const auto midi = [&](int index) {
        return juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size())) && state.tracks[static_cast<size_t>(index)].isMidi;
    };
    if (midi(auditionTrack) || midi(track)) resetPlugins();
    auditionTrack = track;
    auditionLane = lane;
    mixer->setAudition(track, lane);
    mixer->reset();
}

void Session::setMonitoring(std::vector<RecordRoute> routes, int tuneTrack)
{
    std::erase_if(routes, [](const RecordRoute& route) { return route.isInternal(); });
    const auto captureRate = sampleRate();
    std::vector<RecentAudioTrack> history;
    if (!looperOnly)
    {
        constexpr auto budget = 64 * 1024 * 1024;
        int channels = 0;
        for (const auto& route : routes)
            if (!route.midi && route.meterInput) channels += route.channels();
        const auto capacity = channels > 0
            ? std::min(juce::roundToInt(captureRate * 30), budget / (channels * static_cast<int>(sizeof(float)))) : 0;
        try
        {
            history.resize(routes.size());
            for (size_t i = 0; i < routes.size(); ++i)
                if (!routes[i].midi && routes[i].meterInput)
                {
                    auto& recording = history[i].samples;
                    recording.setSize(routes[i].channels(), capacity);
                    recording.clear();
                }
        }
        catch (const std::bad_alloc&)
        {
            history.clear();
        }
    }
    const std::scoped_lock guard(mutex);
    if (captureRate == rate)
        for (size_t i = 0; i < history.size(); ++i)
        {
            const auto& route = routes[i];
            if (history[i].samples.getNumSamples() == 0 || !juce::isPositiveAndBelow(route.track, state.tracks.size())) continue;
            history[i].track = state.tracks[static_cast<size_t>(route.track)].id;
            for (size_t old = 0; old < recentAudio.size(); ++old)
            {
                const auto& previous = monitoring[old];
                if (recentAudio[old].track == history[i].track && previous.lane(0) == route.lane(0) &&
                    previous.lane(1) == route.lane(1) &&
                    recentAudio[old].samples.getNumChannels() == history[i].samples.getNumChannels() &&
                    recentAudio[old].samples.getNumSamples() == history[i].samples.getNumSamples())
                {
                    std::swap(history[i], recentAudio[old]);
                    break;
                }
            }
        }
    else history.clear();
    recentAudio.swap(history);
    for (auto& route : routes)
        if (juce::isPositiveAndBelow(route.track, state.tracks.size()) &&
            studio::RecordingInput::isApplication(state.tracks[static_cast<size_t>(route.track)].inputDevice))
            route.monitorAudible = false;
    monitoring = std::move(routes);
    monitorSources.clear();
    monitorChannels.clear();
    for (const auto& route : monitoring)
    {
        std::array<int, 2> channels {};
        for (int i = 0; i < route.sourceChannels(); ++i)
        {
            const auto lane = route.lane(i);
            const auto found = std::find(monitorSources.begin(), monitorSources.end(), lane);
            channels[i] = static_cast<int>(found - monitorSources.begin());
            if (found == monitorSources.end())
                monitorSources.push_back(lane);
        }
        if (route.sourceChannels() < 2)
            channels[1] = channels[0];
        monitorChannels.push_back(channels);
    }
    monitorBuffer.setSize(static_cast<int>(monitorSources.size()), Mixer::blockSize);
    monitorPeaks.assign(monitorSources.size(), 0.0f);
    monitoredTunerTrack = tuneTrack;
    inputPitch.clear();
}

studio::PitchTuner::Snapshot Session::tunerSnapshot() const
{
    const std::scoped_lock guard(mutex);
    return inputPitch.snapshot(rate);
}

void Session::RecentAudioTrack::append(const float* left, const float* right, int frames, int64_t at, bool moving, int64_t delay)
{
    const auto capacity = samples.getNumSamples();
    if (capacity == 0 || frames == 0) return;
    if (ready != 0 && position == at && advancing && !moving) return;
    if (ready != 0 && (position != at || advancing != moving || (moving && placementDelay != delay)))
        clear();
    const auto skipped = std::max(0, frames - capacity);
    const auto length = frames - skipped;
    const auto first = std::min(length, capacity - cursor);
    const auto copy = [&](int channel, const float* source) {
        samples.copyFrom(channel, cursor, source + skipped, first);
        if (first < length)
            samples.copyFrom(channel, 0, source + skipped + first, length - first);
    };
    copy(0, left);
    if (samples.getNumChannels() == 2) copy(1, right);
    cursor = (cursor + length) % capacity;
    ready = std::min(capacity, ready + length);
    position = moving ? at + frames : at;
    advancing = moving;
    placementDelay = delay;
}

void Session::clearRecentAudio()
{
    for (auto& track : recentAudio)
        if (track.ready > 0) track.clear();
}

bool Session::canCaptureRecentAudio() const
{
    const std::scoped_lock guard(mutex);
    return takes.empty() && std::any_of(recentAudio.begin(), recentAudio.end(), [&](const RecentAudioTrack& item) {
        return item.ready > 0 && !item.track.isNull() && std::any_of(state.tracks.begin(), state.tracks.end(),
            [&](const Track& track) {
                return track.id == item.track && track.acceptsAudio() && !track.frozen && track.editLock == EditLock::none;
            });
    });
}

juce::String Session::captureRecentAudio(std::vector<int>& indices) try
{
    indices.clear();
    struct Capture
    {
        size_t slot = 0;
        juce::Uuid track;
        int frames = 0, channels = 0;
        RecentAudioTrack data;
    };
    std::vector<Capture> captures;
    double captureRate = 0;
    int64_t limit = 0;
    uint64_t revision = 0;
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty()) return "Stop recording before capturing recent audio.";
        captureRate = rate;
        limit = static_cast<int64_t>(std::llround(maxTime * rate));
        revision = state.revision;
        int64_t bytes = 0;
        for (size_t i = 0; i < recentAudio.size(); ++i)
        {
            const auto& item = recentAudio[i];
            if (item.ready == 0 || item.track.isNull()) continue;
            const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& candidate) {
                return candidate.id == item.track && candidate.acceptsAudio() && !candidate.frozen &&
                    candidate.editLock == EditLock::none;
            });
            if (track == state.tracks.end()) continue;
            captures.push_back({i, item.track, item.samples.getNumSamples(), item.samples.getNumChannels()});
            bytes += static_cast<int64_t>(item.ready) * item.samples.getNumChannels() * sizeof(float);
        }
        if (bytes > availableMemory()) return "The captured audio would exceed the project audio memory budget.";
    }
    if (captures.empty()) return "Arm an audio track and play before capturing recent audio.";
    for (auto& capture : captures)
    {
        capture.data.track = capture.track;
        capture.data.samples.setSize(capture.channels, capture.frames);
        capture.data.samples.clear();
    }
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty() || state.revision != revision || captureRate != rate ||
            std::any_of(captures.begin(), captures.end(), [&](const Capture& item) {
                return item.slot >= recentAudio.size() || recentAudio[item.slot].track != item.track ||
                    recentAudio[item.slot].samples.getNumSamples() != item.frames ||
                    recentAudio[item.slot].samples.getNumChannels() != item.channels;
            }))
            return "The audio inputs changed before the take could be captured.";
        for (auto& item : captures) std::swap(item.data, recentAudio[item.slot]);
    }
    std::vector<std::pair<juce::Uuid, Clip>> captured;
    int64_t capturedBytes = 0;
    for (auto& capture : captures)
    {
        const auto& buffer = capture.data;
        const auto position = buffer.advancing ? buffer.position - buffer.ready - buffer.placementDelay : buffer.position;
        const auto start = std::max<int64_t>(0, position);
        const auto count = std::min(position + buffer.ready, limit) - start;
        if (count <= 0) continue;
        capturedBytes += count * capture.channels * static_cast<int64_t>(sizeof(float));
        auto source = std::make_shared<AudioSource>();
        source->name = "Captured audio";
        source->rate = captureRate;
        source->samples.setSize(capture.channels, static_cast<int>(count));
        const auto oldest = (buffer.cursor + capture.frames - buffer.ready) % capture.frames;
        const auto first = (oldest + static_cast<int>(start - position)) % capture.frames;
        const auto left = std::min(static_cast<int>(count), capture.frames - first);
        for (int channel = 0; channel < capture.channels; ++channel)
        {
            source->samples.copyFrom(channel, 0, buffer.samples, channel, first, left);
            if (count > left)
                source->samples.copyFrom(channel, left, buffer.samples, channel, 0, static_cast<int>(count) - left);
        }
        buildPeaks(*source);
        captured.emplace_back(capture.track, Clip{source, start / captureRate, 0, source->duration()});
    }
    if (captured.empty()) return "The captured audio falls outside the project timeline.";
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != revision || captureRate != rate)
        return "The project changed before the take could be added.";
    if (capturedBytes > availableMemory()) return "The captured audio would exceed the project audio memory budget.";
    state.clips.reserve(state.clips.size() + captured.size());
    indices.reserve(captured.size());
    checkpoint();
    for (auto& [id, clip] : captured)
    {
        const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == id; });
        clip.track = static_cast<int>(track - state.tracks.begin());
        indices.push_back(static_cast<int>(state.clips.size()));
        state.clips.push_back(std::move(clip));
    }
    return {};
}
catch (const std::bad_alloc&)
{
    return "Could not allocate memory for the captured audio.";
}

juce::String Session::prepareFreeze(int index, FreezeRequest& work) try
{
    work = {};
    work.index = index;
    work.plugins = pluginChanges();
    auto& isolated = work.isolated;
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty() || !validTrack(state, index) || state.tracks[static_cast<size_t>(index)].frozen)
            return "Select an unfrozen track and stop recording before freezing.";
        if (!state.tracks[static_cast<size_t>(index)].acceptsAudio())
            return "Freeze is available on audio tracks.";
        if (studio::requiresHardwarePrint(state) && state.hardwareInsert.track == state.tracks[static_cast<size_t>(index)].id)
            return studio::hardwareOfflineMessage;
        isolated.bpm = state.bpm;
        isolated.signature = state.signature;
        isolated.tempoChanges = state.tempoChanges;
        isolated.tracks.push_back(state.tracks[static_cast<size_t>(index)]);
        isolated.tracks.front().outputGroup = juce::Uuid::null();
        isolated.tracks.front().sends = {};
        for (auto clip : state.clips)
            if (clip.track == index && clip.lane == 0 && !clip.muted)
            {
                clip.track = 0;
                isolated.clips.push_back(std::move(clip));
            }
        if (isolated.clips.empty()) return "This track has no audible clips to freeze.";
        studio::includeSidechainRenderSources(isolated, state);
        studio::prepareFreezeControls(isolated, state);
        work.revision = state.revision;
        work.renderRate = rate;
        work.budget = availableMemory();
    }
    auto& track = isolated.tracks.front();
    track.mix.gain = 1;
    track.mix.pan = 0;
    track.mix.sharedReverbSend = 0;
    track.mix.sharedDelaySend = 0;
    track.mix.muted = track.mix.solo = false;
    track.automation[static_cast<size_t>(AutomationParameter::gain)].clear();
    track.automation[static_cast<size_t>(AutomationParameter::balance)].clear();
    return work.prepareProcessors();
}
catch (const std::bad_alloc&)
{
    return "Windows could not allocate enough memory to freeze this track.";
}

juce::String Session::FreezeRequest::render(const ExportProgress& progress) try
{
    audio.reset();
    if (isolated.tracks.empty()) return "Select an unfrozen track and stop recording before freezing.";
    auto& track = isolated.tracks.front();
    if (const auto error = Drummer::prepareBacking(isolated, renderRate, juce::Uuid::null()); error.isNotEmpty())
        return error;
    auto earliest = maxTime;
    for (const auto& clip : isolated.clips)
        if (clip.track == 0) earliest = std::min(earliest, clip.start);
    first = static_cast<int64_t>(std::floor(earliest * renderRate));
    const auto last = std::min<int64_t>(static_cast<int64_t>(maxTime * renderRate), Mixer::endFrame(isolated, renderRate));
    const auto frames = last - first;
    if (frames <= 0 || frames > std::numeric_limits<int>::max() || frames > budget / static_cast<int64_t>(2 * sizeof(float)))
        return "The frozen audio would exceed the project's audio memory budget.";

    auto source = std::make_shared<AudioSource>();
    source->name = track.name + " (frozen)";
    source->rate = renderRate;
    source->samples.setSize(2, static_cast<int>(frames));
    Mixer renderer(renderRate, isolated.tracks.size(), false);
    for (int64_t offset = 0; offset < frames; offset += 4096)
    {
        if (progress && !progress(static_cast<double>(offset) / frames, ExportPhase::rendering))
            return "Render cancelled.";
        float* output[] {source->samples.getWritePointer(0, static_cast<int>(offset)),
                         source->samples.getWritePointer(1, static_cast<int>(offset))};
        renderer.render(isolated, output, 2, static_cast<int>(std::min<int64_t>(4096, frames - offset)), first + offset);
        if (const auto error = renderer.mediaReadError(); error.isNotEmpty()) return error;
    }
    if (progress && !progress(1.0, ExportPhase::finishing)) return "Render cancelled.";
    Session::buildPeaks(*source);
    audio = std::move(source);
    return {};
}
catch (const std::bad_alloc&)
{
    return "Windows could not allocate enough memory to freeze this track.";
}

juce::String Session::applyFreeze(const FreezeRequest& work) try
{
    const auto index = work.index;
    if (!work.audio || work.isolated.tracks.empty() || work.plugins != pluginChanges())
        return "The project changed while freezing the track.";
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != work.revision || rate != work.renderRate ||
        !validTrack(state, index) || state.tracks[static_cast<size_t>(index)].id != work.isolated.tracks.front().id ||
        state.tracks[static_cast<size_t>(index)].frozen)
        return "The project changed while freezing the track.";
    state.clips.reserve(state.clips.size() + 1);
    Clip frozen {work.audio, work.first / work.renderRate, 0, work.audio->duration(), 1, false, index};
    frozen.lane = Clip::frozenLane;
    checkpoint();
    state.clips.push_back(std::move(frozen));
    state.tracks[static_cast<size_t>(index)].frozen = true;
    resetMixer();
    return {};
}
catch (const std::bad_alloc&)
{
    return "Windows could not allocate enough memory to freeze this track.";
}

juce::String Session::freezeTrack(int index)
{
    FreezeRequest work;
    if (auto error = prepareFreeze(index, work); error.isNotEmpty()) return error;
    if (auto error = work.render(); error.isNotEmpty()) return error;
    return applyFreeze(work);
}

bool Session::unfreezeTrack(int index)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !validTrack(state, index) || !state.tracks[static_cast<size_t>(index)].frozen)
        return false;
    checkpoint();
    state.tracks[static_cast<size_t>(index)].frozen = false;
    std::erase_if(state.clips, [=](const Clip& clip) { return clip.track == index && clip.lane == Clip::frozenLane; });
    resetMixer();
    return true;
}
