#include "Session.h"
#include "ClipGrouping.h"
#include "EditLockChecks.h"
#include "Mixer.h"
#include "TrackCopySettings.h"
#include "SidechainRouting.h"
#include <map>
#include <numeric>

namespace
{
std::vector<int> selectedRows(const Arrangement& project, const std::vector<juce::Uuid>& selection)
{
    std::vector<int> rows;
    for (size_t row = 0; row < project.tracks.size(); ++row)
        if (std::find(selection.begin(), selection.end(), project.tracks[row].id) != selection.end())
            rows.push_back(static_cast<int>(row));
    if (rows.size() != selection.size()) rows.clear();
    return rows;
}

std::vector<int> trackBlockOrder(const Arrangement& project, const std::vector<juce::Uuid>& selection,
                                 std::optional<juce::Uuid> before)
{
    const auto rows = selectedRows(project, selection);
    if (rows.empty()) return {};
    const auto end = static_cast<int>(project.tracks.size());
    int boundary = end;
    if (before)
    {
        const auto anchor = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& track) { return track.id == *before; });
        if (anchor == project.tracks.end()) return {};
        boundary = static_cast<int>(anchor - project.tracks.begin());
        if (std::binary_search(rows.begin(), rows.end(), boundary)) return {};
    }
    std::vector<int> order;
    order.reserve(project.tracks.size());
    for (int i = 0; i < end; ++i)
        if (!std::binary_search(rows.begin(), rows.end(), i)) order.push_back(i);
    const auto insert = std::lower_bound(order.begin(), order.end(), boundary);
    order.insert(insert, rows.begin(), rows.end());
    bool changed = false;
    for (int i = 0; i < end; ++i)
        if (const auto previous = order[static_cast<size_t>(i)]; previous != i)
        {
            if (project.tracks[static_cast<size_t>(previous)].editLock != EditLock::none) return {};
            changed = true;
        }
    return changed ? order : std::vector<int>{};
}

bool hasComp(const Arrangement& project, int row, TimeRange range)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(project.tracks.size()))) return false;
    const auto& track = project.tracks[static_cast<size_t>(row)];
    if (track.frozen || track.isGroup) return false;
    bool comp = false, takes = false;
    const auto include = [&](int lane, double start, double end) {
        if (lane < 0 || (range.valid() && (end <= range.start || start >= range.end))) return;
        comp |= lane == 0;
        takes |= lane > 0;
    };
    if (track.isMidi)
    {
        const auto timing = project.timing();
        for (const auto& clip : project.midiClips)
            if (clip.track == track.id)
                include(clip.takeLane, timing.midiTimeAtQuarter(clip.beat), timing.midiTimeAtQuarter(clip.end()));
    }
    else
        for (const auto& clip : project.clips)
            if (clip.track == row) include(clip.lane, clip.start, clip.end());
    return comp && takes;
}

template<class Clips, class BelongsToTrack, class Lane, class Span>
std::vector<bool> compCoverage(const Clips& clips, BelongsToTrack belongs, Lane lane, Span span)
{
    std::vector<TimeRange> covered;
    for (const auto& clip : clips)
        if (belongs(clip) && lane(clip) == 0) covered.push_back(span(clip));
    std::sort(covered.begin(), covered.end(), [](auto a, auto b) { return a.start < b.start; });
    std::vector<TimeRange> joined;
    constexpr double epsilon = 1.0e-7;
    for (const auto& range : covered)
        if (joined.empty() || range.start > joined.back().end + epsilon) joined.push_back(range);
        else joined.back().end = std::max(range.end, joined.back().end);

    std::vector<bool> remove(clips.size());
    for (size_t i = 0; i < clips.size(); ++i)
    {
        const auto& clip = clips[i];
        if (!belongs(clip) || lane(clip) <= 0) continue;
        const auto range = span(clip);
        const auto next = std::upper_bound(joined.begin(), joined.end(), range.start + epsilon,
            [](double start, const auto& section) { return start < section.start; });
        if (next == joined.begin() || std::prev(next)->end < range.end - epsilon) continue;
        if (clip.editLock != EditLock::none) return {};
        remove[i] = true;
    }
    if (std::none_of(remove.begin(), remove.end(), [](bool coveredTake) { return coveredTake; })) return {};
    return remove;
}

std::vector<bool> flattenableTakes(const Arrangement& project, int row)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(project.tracks.size()))) return {};
    const auto& track = project.tracks[static_cast<size_t>(row)];
    if (track.isGroup || track.frozen || track.editLock != EditLock::none) return {};
    if (track.isMidi)
        return compCoverage(project.midiClips, [&](const auto& clip) { return clip.track == track.id; },
            [](const auto& clip) { return clip.takeLane; },
            [](const auto& clip) { return TimeRange{clip.beat, clip.end()}; });
    return compCoverage(project.clips, [row](const auto& clip) { return clip.track == row; },
        [](const auto& clip) { return clip.lane; },
        [](const auto& clip) { return TimeRange{clip.start, clip.end()}; });
}
}

bool Session::canCopyComp(int track, TimeRange range) const
{
    const std::scoped_lock guard(mutex);
    return takes.empty() && state.tracks.size() < 64 && hasComp(state, track, range);
}

bool Session::canFlattenComp(int track) const
{
    const std::scoped_lock guard(mutex);
    return takes.empty() && !flattenableTakes(state, track).empty();
}

bool Session::flattenComp(const juce::Uuid& id, uint64_t expectedRevision)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision) return false;
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const auto& item) { return item.id == id; });
    const auto removed = flattenableTakes(state, static_cast<int>(track - state.tracks.begin()));
    if (removed.empty()) return false;
    checkpoint();
    const auto eraseCovered = [&](auto& clips) {
        const auto* first = clips.data();
        std::erase_if(clips, [&](const auto& clip) { return removed[static_cast<size_t>(&clip - first)]; });
    };
    if (track->isMidi) eraseCovered(state.midiClips);
    else eraseCovered(state.clips);
    auditionTrack = -1;
    mixer->setAudition(-1, 0);
    mixer->reset();
    return true;
}

bool Session::removeTracks(const std::vector<juce::Uuid>& tracks)
{
    const std::scoped_lock guard(mutex);
    const auto rows = selectedRows(state, tracks);
    if (!takes.empty() || rows.empty() || std::any_of(rows.begin(), rows.end(), [&](int row) {
            return !studio::mayRemoveTrackContent(state, row);
        })) return false;
    checkpoint();
    for (auto row = rows.rbegin(); row != rows.rend(); ++row) removeTrackAt(*row);
    return true;
}

bool Session::setTrackEditLocks(const std::vector<juce::Uuid>& tracks, EditLock lock)
{
    const std::scoped_lock guard(mutex);
    const auto rows = selectedRows(state, tracks);
    if (!takes.empty() || rows.empty() || std::none_of(rows.begin(), rows.end(), [&](int row) {
            return state.tracks[static_cast<size_t>(row)].editLock != lock;
        })) return false;
    checkpoint();
    for (const auto row : rows) state.tracks[static_cast<size_t>(row)].editLock = lock;
    return true;
}

bool Session::moveTracks(const std::vector<juce::Uuid>& tracks, int direction)
{
    const std::scoped_lock guard(mutex);
    const auto rows = selectedRows(state, tracks);
    if (!takes.empty() || rows.empty() || (direction != -1 && direction != 1)) return false;
    const auto count = static_cast<int>(state.tracks.size());
    std::vector<bool> locked;
    for (const auto& track : state.tracks) locked.push_back(track.editLock != EditLock::none);
    std::vector<bool> selected(state.tracks.size());
    for (const auto row : rows) selected[static_cast<size_t>(row)] = true;
    std::vector<std::pair<int, int>> moves;
    for (int number = 0; number < count; ++number)
    {
        const auto from = direction < 0 ? number : count - 1 - number;
        const auto to = from + direction;
        if (!juce::isPositiveAndBelow(to, count) || !selected[static_cast<size_t>(from)] || selected[static_cast<size_t>(to)])
            continue;
        if (locked[static_cast<size_t>(from)] || locked[static_cast<size_t>(to)]) return false;
        selected[static_cast<size_t>(to)] = true;
        selected[static_cast<size_t>(from)] = false;
        moves.emplace_back(from, to);
    }
    if (moves.empty()) return false;
    checkpoint();
    for (const auto& [from, to] : moves) moveTrackTo(from, to);
    return true;
}

bool Session::canMoveTrackBlock(const std::vector<juce::Uuid>& tracks, std::optional<juce::Uuid> before) const
{
    const std::scoped_lock guard(mutex);
    return takes.empty() && !trackBlockOrder(state, tracks, before).empty();
}

bool Session::moveTrackBlock(const std::vector<juce::Uuid>& tracks, std::optional<juce::Uuid> before)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty()) return false;
    const auto order = trackBlockOrder(state, tracks, before);
    if (order.empty()) return false;
    std::vector<int> current(order.size());
    std::iota(current.begin(), current.end(), 0);
    checkpoint();
    for (size_t row = 0; row < order.size(); ++row)
    {
        const auto target = current.begin() + static_cast<int>(row);
        const auto source = std::find(target, current.end(), order[row]);
        if (source == target) continue;
        moveTrackTo(static_cast<int>(source - current.begin()), static_cast<int>(row));
        std::rotate(target, source, std::next(source));
    }
    return true;
}

bool Session::renameTracks(const std::vector<juce::Uuid>& tracks, const juce::String& prefix)
{
    const std::scoped_lock guard(mutex);
    const auto rows = selectedRows(state, tracks);
    const auto name = prefix.trim().substring(0, 116);
    if (!takes.empty() || rows.empty() || name.isEmpty()) return false;
    std::vector<juce::String> names;
    bool changed = false;
    for (size_t number = 0; number < rows.size(); ++number)
    {
        const auto suffix = rows.size() == 1 ? juce::String{} : " " + juce::String(static_cast<int>(number + 1));
        names.push_back(name + suffix);
        changed |= state.tracks[static_cast<size_t>(rows[number])].name != names.back();
    }
    if (!changed) return false;
    checkpoint();
    for (size_t number = 0; number < rows.size(); ++number)
        state.tracks[static_cast<size_t>(rows[number])].name = std::move(names[number]);
    return true;
}

bool Session::colourTracks(const std::vector<juce::Uuid>& tracks, int preset)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || preset < -1 || preset >= Track::colourPresets) return false;
    const auto rows = selectedRows(state, tracks);
    const auto changeMaster = state.master.colourPreset != preset &&
        std::find(tracks.begin(), tracks.end(), state.master.id) != tracks.end();
    if (!changeMaster && std::none_of(rows.begin(), rows.end(), [&](int row) {
        return state.tracks[static_cast<size_t>(row)].colourPreset != preset;
    })) return false;
    checkpoint();
    if (changeMaster) state.master.colourPreset = preset;
    for (const auto row : rows) state.tracks[static_cast<size_t>(row)].colourPreset = preset;
    return true;
}

namespace
{
juce::String collectTrackContents(const Arrangement& source, Arrangement& copy,
                                  bool settingsOnly = false, std::optional<TimeRange> comp = {})
{
    if (settingsOnly)
    {
        for (auto& track : copy.tracks) studio::clearCopiedTrackAutomation(track);
        return {};
    }

    std::map<juce::Uuid, int> localRows;
    for (size_t row = 0; row < copy.tracks.size(); ++row)
        localRows.emplace(copy.tracks[row].id, static_cast<int>(row));
    std::vector<int> audioRows(source.tracks.size(), -1);
    for (size_t row = 0; row < source.tracks.size(); ++row)
        if (const auto local = localRows.find(source.tracks[row].id); local != localRows.end())
            audioRows[row] = local->second;

    const auto timing = source.timing();
    for (auto clip : source.clips)
    {
        const auto row = audioRows[static_cast<size_t>(clip.track)];
        if (row < 0 || (comp && clip.lane != 0)) continue;
        if (comp && comp->valid())
        {
            const auto begin = std::max(comp->start, clip.start);
            const auto end = std::min(comp->end, clip.end());
            if (end <= begin) continue;
            if (begin != clip.start || end != clip.end()) clip = clip.section(begin, end, timing);
        }
        clip.track = row;
        copy.clips.push_back(std::move(clip));
    }
    for (auto clip : source.midiClips)
    {
        if (!localRows.contains(clip.track) || (comp && clip.takeLane != 0)) continue;
        if (comp && comp->valid())
        {
            const auto begin = std::max(clip.beat, timing.midiQuarterAtTime(comp->start));
            const auto end = std::min(clip.end(), timing.midiQuarterAtTime(comp->end));
            if (end <= begin) continue;
            if (begin != clip.beat || end != clip.end())
            {
                auto part = sliceMidiClip(clip, begin, end, begin, true);
                if (!part) return "The copied comp exceeds the MIDI event limit.";
                clip = std::move(*part);
            }
        }
        copy.midiClips.push_back(std::move(clip));
    }
    if (!comp)
        for (const auto& track : copy.tracks)
            if (const auto alternatives = source.trackAlternatives.find(track.id); alternatives != source.trackAlternatives.end())
                copy.trackAlternatives.emplace(track.id, alternatives->second);
    return {};
}
}

Arrangement Session::copyTracks(const Arrangement& project, const std::vector<juce::Uuid>& selection)
{
    Arrangement copy;
    for (const auto row : selectedRows(project, selection))
        copy.tracks.push_back(project.tracks[static_cast<size_t>(row)]);
    collectTrackContents(project, copy);
    return copy;
}

juce::String Session::pasteTracks(Arrangement copy, std::optional<juce::Uuid> before, std::vector<juce::Uuid>& destinations)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || copy.tracks.empty()) return "There are no tracks available to paste.";
    auto anchor = state.tracks.end();
    if (before)
    {
        anchor = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const auto& track) { return track.id == *before; });
        if (anchor == state.tracks.end()) return "The insertion track is unavailable.";
    }
    if (availableMemory(&copy) < 0) return "The copied tracks exceed the project audio memory limit.";
    const auto lastQuarter = state.timing().quarterAtTime(maxTime);
    const auto pastEnd = [&](const MidiClip& clip) { return clip.end() > lastQuarter; };
    if (std::any_of(copy.midiClips.begin(), copy.midiClips.end(), pastEnd) ||
        std::any_of(copy.trackAlternatives.begin(), copy.trackAlternatives.end(), [&](const auto& entry) {
            return std::any_of(entry.second.stored.begin(), entry.second.stored.end(), [&](const auto& option) {
                return std::any_of(option.content->midi.begin(), option.content->midi.end(), pastEnd);
            });
        }))
        return "A copied MIDI clip extends past the destination timeline.";
    return insertTrackCopies(std::move(copy), static_cast<int>(anchor - state.tracks.begin()), destinations, "");
}

juce::String Session::duplicateTracks(std::vector<Track> copies, bool settingsOnly, uint64_t revision,
                                       std::vector<juce::Uuid>& destinations, std::optional<TimeRange> comp, std::optional<int> insertion)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != revision || copies.empty())
        return "The tracks changed before they could be duplicated.";
    std::vector<juce::Uuid> selection;
    for (const auto& track : copies) selection.push_back(track.id);
    const auto rows = selectedRows(state, selection);
    if (rows.empty()) return "The selected tracks have changed.";
    if (comp && (settingsOnly || rows.size() != 1 || !hasComp(state, rows.front(), *comp)))
        return "Choose a track with takes and a main-lane comp in the selected range.";

    Arrangement copy;
    copy.tracks = std::move(copies);
    if (const auto error = collectTrackContents(state, copy, settingsOnly, comp); error.isNotEmpty()) return error;
    if (comp)
    {
        auto& track = copy.tracks.front();
        track.mix.muted = true;
        track.mix.solo = false;
        track.monitor = false;
    }
    const auto index = insertion.value_or(rows.back() + 1);
    if (index < 0 || index > static_cast<int>(state.tracks.size())) return "The insertion track is unavailable.";
    return insertTrackCopies(std::move(copy), index, destinations, comp ? " Comp" : " Copy");
}

juce::String Session::insertTrackCopies(Arrangement copy, int insertion, std::vector<juce::Uuid>& destinations,
                                        const char* suffix, TrackCopyMove moves, std::unique_ptr<Mixer> preparedMixer)
{
    if (state.tracks.size() + copy.tracks.size() > 64) return "The project supports up to 64 tracks.";
    if (state.midiClips.size() + copy.midiClips.size() > 4096) return "The project has reached its MIDI clip limit.";

    std::map<juce::Uuid, juce::Uuid> newIds;
    std::map<juce::Uuid, std::pair<juce::Uuid, int>> editGroups;
    std::vector<juce::Uuid> result;
    for (const auto& track : copy.tracks)
    {
        const juce::Uuid id;
        newIds.emplace(track.id, id);
        result.push_back(id);
        if (!track.editGroup.isNull()) ++editGroups[track.editGroup].second;
    }
    const auto groupId = [&](const juce::Uuid& id) {
        if (const auto group = newIds.find(id); group != newIds.end()) return group->second;
        if (std::any_of(state.tracks.begin(), state.tracks.end(), [&](const auto& track) { return track.isGroup && track.id == id; }))
            return id;
        return juce::Uuid::null();
    };

    std::map<juce::Uuid, TrackAlternatives> alternatives;
    // The same source group can span tracks and be recalled from their stored alternatives.
    std::map<juce::Uuid, juce::Uuid> groups;
    const auto remapTrack = [&](juce::Uuid& id) {
        if (const auto found = newIds.find(id); found != newIds.end()) id = found->second;
    };
    std::map<juce::Uuid, juce::Uuid> newMidiIds;
    for (const auto& clip : copy.midiClips) newMidiIds.try_emplace(clip.id);
    const auto assignMidi = [&](MidiClip& clip, const juce::Uuid& id) {
        clip.track = id;
        const auto copied = newMidiIds.find(clip.id);
        clip.id = copied == newMidiIds.end() ? juce::Uuid() : copied->second;
        if (clip.compSource)
        {
            if (const auto source = newMidiIds.find(clip.compSource->id); source != newMidiIds.end())
                clip.compSource->id = source->second;
            else
                clip.compSource.reset();
        }
        clip.patternLink = juce::Uuid::null();
        if (clip.drummer) remapTrack(clip.drummer->rhythm);
        if (clip.band)
        {
            remapTrack(clip.band->harmony);
            remapTrack(clip.band->rhythm);
        }
        studio::assignCopiedClipGroup(clip, groups);
        clip.editLock = EditLock::none;
    };
    for (auto& track : copy.tracks)
    {
        const auto newId = newIds.at(track.id);
        if (auto found = copy.trackAlternatives.find(track.id); found != copy.trackAlternatives.end())
        {
            auto choices = std::move(found->second);
            const auto linked = editGroups.find(track.editGroup);
            std::erase_if(choices.stored, [&](const auto& option) {
                return !option.compGroup.isNull() && (option.compGroup != track.editGroup ||
                    linked == editGroups.end() || linked->second.second < 2);
            });
            for (auto& option : choices.stored)
            {
                if (!option.compGroup.isNull()) option.compGroup = linked->second.first;
                auto content = std::make_shared<AlternativeContent>(*option.content);
                for (auto& clip : content->audio) studio::assignCopiedClipGroup(clip, groups);
                for (auto& clip : content->midi) assignMidi(clip, newId);
                option.content = std::move(content);
            }
            alternatives.emplace(newId, std::move(choices));
        }
        std::optional<Track> macroSource;
        if (track.hostMacros)
        {
            studio::limitHostMacrosToPatch(track);
            macroSource = track;
        }
        track.id = newId;
        track.editLock = EditLock::none;
        if (*suffix != '\0') track.name = track.name.substring(0, 115) + suffix;
        track.outputGroup = groupId(track.outputGroup);
        if (const auto key = newIds.find(track.internalInputSource); key != newIds.end()) track.internalInputSource = key->second;
        if (const auto key = newIds.find(track.dynamicsKey); key != newIds.end()) track.dynamicsKey = key->second;
        else if (std::none_of(state.tracks.begin(), state.tracks.end(), [&](const Track& source) {
            return (source.acceptsAudio() || source.isGroup) && source.id == track.dynamicsKey;
        })) track.dynamicsKey = juce::Uuid::null();
        for (auto& slot : track.plugins)
        {
            slot.id = juce::Uuid{};
            remapTrack(slot.sidechainSource);
        }
        if (track.instrument) track.instrument->id = juce::Uuid{};
        if (macroSource) studio::remapLocalHostMacros(track, *macroSource);
        for (auto& send : track.sends)
        {
            send.bus = groupId(send.bus);
            if (send.bus.isNull()) send = {};
        }
        if (const auto group = editGroups.find(track.editGroup); group != editGroups.end())
            track.editGroup = group->second.second > 1 ? group->second.first : juce::Uuid::null();
    }
    for (auto& clip : copy.clips)
    {
        clip.track += insertion;
        studio::assignCopiedClipGroup(clip, groups);
        clip.editLock = EditLock::none;
    }
    struct CopiedPatternLink { juce::Uuid id; size_t members = 0; };
    std::map<juce::Uuid, CopiedPatternLink> patternLinks;
    for (const auto& clip : copy.midiClips)
        if (!clip.patternLink.isNull()) ++patternLinks[clip.patternLink].members;
    for (auto& clip : copy.midiClips)
    {
        const auto link = patternLinks.find(clip.patternLink);
        assignMidi(clip, newIds.at(clip.track));
        if (link != patternLinks.end() && link->second.members > 1) clip.patternLink = link->second.id;
    }

    for (auto& [index, clip] : moves.audio)
    {
        juce::ignoreUnused(index);
        clip.track += insertion;
    }
    for (auto& [index, clip] : moves.midi)
    {
        juce::ignoreUnused(index);
        clip.track = newIds.at(clip.track);
    }

    auto routed = state.tracks;
    routed.insert(routed.end(), copy.tracks.begin(), copy.tracks.end());
    if (!studio::sidechainRoutingValid(routed, state.master))
        return "The copied tracks would create a sidechain feedback loop.";

    state.tracks.reserve(state.tracks.size() + copy.tracks.size());
    state.clips.reserve(state.clips.size() + copy.clips.size());
    state.midiClips.reserve(state.midiClips.size() + copy.midiClips.size());
    checkpoint();
    state.trackAlternatives.merge(alternatives);
    const auto added = static_cast<int>(copy.tracks.size());
    for (auto& clip : state.clips)
        if (clip.track >= insertion) clip.track += added;
    state.tracks.insert(state.tracks.begin() + insertion, std::make_move_iterator(copy.tracks.begin()), std::make_move_iterator(copy.tracks.end()));
    state.clips.insert(state.clips.end(), std::make_move_iterator(copy.clips.begin()), std::make_move_iterator(copy.clips.end()));
    state.midiClips.insert(state.midiClips.end(), std::make_move_iterator(copy.midiClips.begin()), std::make_move_iterator(copy.midiClips.end()));
    for (auto& [index, clip] : moves.audio) state.clips[static_cast<size_t>(index)] = std::move(clip);
    for (auto& [index, clip] : moves.midi) state.midiClips[static_cast<size_t>(index)] = std::move(clip);
    auditionTrack = -1;
    resetMixer(std::move(preparedMixer));
    destinations = std::move(result);
    return {};
}
