#include "Session.h"
#include "ClipGrouping.h"
#include "EditLockChecks.h"
#include "Mixer.h"
#include "MidiTakeComp.h"

namespace
{
auto findTrack(const Arrangement& project, const juce::Uuid& id)
{
    return std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& track) { return track.id == id; });
}

bool takeAlternativeName(const TrackAlternatives& alternatives, const juce::String& name)
{
    return name.isNotEmpty() && name.length() <= 120 && !alternatives.activeName.equalsIgnoreCase(name) &&
           std::none_of(alternatives.stored.begin(), alternatives.stored.end(), [&](const auto& entry) {
               return entry.name.equalsIgnoreCase(name);
           });
}

std::shared_ptr<const AlternativeContent> captureMainLane(const Arrangement& project, int index)
{
    auto content = std::make_shared<AlternativeContent>();
    const auto track = project.tracks[static_cast<size_t>(index)].id;
    for (const auto& clip : project.clips)
        if (clip.track == index && clip.lane == 0)
            content->audio.emplace_back(clip).track = 0;
    for (const auto& clip : project.midiClips)
        if (clip.track == track && clip.takeLane == 0)
            content->midi.emplace_back(clip).patternLink = juce::Uuid::null();
    return content;
}

const TrackAlternatives::Stored* findLinkedComp(const Arrangement& project, const juce::Uuid& track,
                                                const juce::Uuid& group, const juce::String& name)
{
    const auto choices = project.trackAlternatives.find(track);
    if (choices == project.trackAlternatives.end()) return nullptr;
    const auto found = std::find_if(choices->second.stored.begin(), choices->second.stored.end(), [&](const auto& item) {
        return item.compGroup == group && item.name.equalsIgnoreCase(name);
    });
    return found == choices->second.stored.end() ? nullptr : &*found;
}

std::vector<int> linkedCompRows(const Arrangement& project, const juce::Uuid& id)
{
    const auto track = findTrack(project, id);
    std::vector<int> rows;
    if (track != project.tracks.end() && !track->editGroup.isNull())
        for (int row = 0; row < static_cast<int>(project.tracks.size()); ++row)
            if (const auto& peer = project.tracks[static_cast<size_t>(row)]; peer.acceptsAudio() && peer.editGroup == track->editGroup)
                rows.push_back(row);
    return rows;
}

bool saveRecordingAlternative(Arrangement& project, int row)
{
    auto& choices = project.trackAlternatives[project.tracks[static_cast<size_t>(row)].id];
    if (choices.stored.size() >= TrackAlternatives::maximumStored) return false;
    const auto nextName = [&] {
        juce::String name;
        do { name = "Take " + juce::String(++choices.lastRecordingTake); }
        while (!takeAlternativeName(choices, name));
        return name;
    };
    if (choices.lastRecordingTake == 0 && choices.stored.empty() && choices.activeName == "Main")
        choices.activeName = nextName();
    const auto name = nextName();
    choices.stored.push_back({choices.activeName, captureMainLane(project, row)});
    choices.activeName = name;
    return true;
}

bool mayChangeMainLane(const Arrangement& project, int row)
{
    const auto& track = project.tracks[static_cast<size_t>(row)];
    return !track.frozen && !track.isGroup && track.editLock == EditLock::none &&
        std::none_of(project.clips.begin(), project.clips.end(), [&](const auto& clip) {
            return clip.track == row && clip.lane == 0 && clip.editLock != EditLock::none;
        }) && std::none_of(project.midiClips.begin(), project.midiClips.end(), [&](const auto& clip) {
            return clip.track == track.id && clip.takeLane == 0 && clip.editLock != EditLock::none;
        });
}
}

juce::String Session::commitRecordingPass(std::vector<Clip> audio, std::vector<MidiClip>& midi, bool preservePrevious)
{
    auto next = state;
    const auto timing = state.timing();
    constexpr auto full = "This track has reached its saved version limit. Remove a stored alternative first.";
    for (auto& clip : audio)
    {
        const auto overlaps = [&](const Clip& old) {
            return old.track == clip.track && old.lane == 0 && old.start < clip.end() && old.end() > clip.start;
        };
        if (std::none_of(state.clips.begin(), state.clips.end(), overlaps))
        {
            next.clips.push_back(std::move(clip));
            continue;
        }
        if (std::any_of(state.clips.begin(), state.clips.end(), [&](const Clip& old) {
                return overlaps(old) && studio::lockedClip(state, old);
            })) return studio::unlockPositionMessage;
        if (preservePrevious && !saveRecordingAlternative(next, clip.track)) return full;
        replaceComp(next.clips, std::move(clip), timing);
    }
    std::erase_if(midi, [&](const MidiClip& clip) {
        const auto overlaps = [&](const MidiClip& old) {
            return old.track == clip.track && old.takeLane == 0 && old.beat < clip.end() && old.end() > clip.beat;
        };
        if (std::none_of(state.midiClips.begin(), state.midiClips.end(), overlaps))
        {
            if (next.midiClips.size() >= 4096) return true;
            next.midiClips.push_back(clip);
            return false;
        }
        const auto track = findTrack(state, clip.track);
        if (track == state.tracks.end()) return true;
        auto replacement = studio::midiComp(next, clip, {});
        if (!replacement || (preservePrevious && !saveRecordingAlternative(next, static_cast<int>(track - state.tracks.begin()))))
            return true;
        next.midiClips = std::move(*replacement);
        return false;
    });
    if (audio.empty() && midi.empty()) return "The MIDI take could not be added. Check clip locks and the MIDI clip limit.";
    checkpoint();
    state.clips.swap(next.clips);
    state.midiClips.swap(next.midiClips);
    state.trackAlternatives.swap(next.trackAlternatives);
    return {};
}

juce::String Session::createTrackAlternative(const juce::Uuid& id, const juce::String& input, bool empty)
{
    const std::scoped_lock guard(mutex);
    const auto track = findTrack(state, id);
    const auto row = static_cast<int>(track - state.tracks.begin());
    if (!takes.empty() || track == state.tracks.end() || !mayChangeMainLane(state, row))
        return "Choose an unlocked track with editable clips.";
    const auto name = input.trim();
    const auto found = state.trackAlternatives.find(id);
    auto choices = found == state.trackAlternatives.end() ? TrackAlternatives{} : found->second;
    if (choices.stored.size() >= TrackAlternatives::maximumStored || !takeAlternativeName(choices, name))
        return "Choose a unique alternative name or remove an existing version if the track is full.";
    choices.stored.push_back({choices.activeName, captureMainLane(state, row)});
    choices.activeName = name;
    checkpoint();
    state.trackAlternatives.insert_or_assign(id, std::move(choices));
    const auto ownsAudio = [&](const Clip& clip) { return clip.track == row && clip.lane == 0; };
    const auto ownsMidi = [&](const MidiClip& clip) { return clip.track == id && clip.takeLane == 0; };
    if (empty)
    {
        std::erase_if(state.clips, ownsAudio);
        std::erase_if(state.midiClips, ownsMidi);
    }
    else
    {
        std::map<juce::Uuid, juce::Uuid> groups;
        for (auto& clip : state.clips)
            if (ownsAudio(clip)) studio::assignCopiedClipGroup(clip, groups);
        for (auto& clip : state.midiClips)
            if (ownsMidi(clip))
            {
                studio::assignCopiedClipGroup(clip, groups);
                clip.patternLink = juce::Uuid::null();
            }
    }
    resetMixer();
    resetPlugins();
    return {};
}

juce::String Session::chooseTrackAlternative(const juce::Uuid& id, size_t option)
{
    const std::scoped_lock guard(mutex);
    const auto track = findTrack(state, id);
    const auto row = static_cast<int>(track - state.tracks.begin());
    const auto choices = state.trackAlternatives.find(id);
    if (!takes.empty() || track == state.tracks.end() || choices == state.trackAlternatives.end() ||
        option >= choices->second.stored.size() || !mayChangeMainLane(state, row))
        return "Choose an unlocked track with editable clips.";
    auto& target = choices->second.stored[option];
    if (!target.compGroup.isNull()) return "Open linked comp versions to recall this comp.";
    const auto ownsMidi = [&](const MidiClip& clip) { return clip.track == id && clip.takeLane == 0; };
    const auto currentMidi = static_cast<size_t>(std::count_if(state.midiClips.begin(), state.midiClips.end(), ownsMidi));
    if (state.midiClips.size() - currentMidi + target.content->midi.size() > 4096 ||
        std::any_of(target.content->midi.begin(), target.content->midi.end(), [&](const auto& clip) {
            return state.timing().timeAtQuarter(clip.end()) > maxTime;
        })) return "That alternative exceeds the current timeline or MIDI clip limit.";
    auto previous = captureMainLane(state, row);
    auto afterAudio = state.clips;
    std::erase_if(afterAudio, [&](const Clip& clip) { return clip.track == row && clip.lane == 0; });
    for (auto clip : target.content->audio)
    {
        clip.track = row;
        afterAudio.push_back(std::move(clip));
    }
    auto afterMidi = state.midiClips;
    std::erase_if(afterMidi, ownsMidi);
    std::set<juce::Uuid> ids;
    for (const auto& clip : afterMidi) ids.insert(clip.id);
    for (auto clip : target.content->midi)
    {
        // Another track or take lane may now own the pattern that this alternative captured.
        while (!ids.insert(clip.id).second) clip.id = juce::Uuid();
        afterMidi.push_back(std::move(clip));
    }
    checkpoint();
    state.clips = std::move(afterAudio);
    state.midiClips = std::move(afterMidi);
    std::swap(choices->second.activeName, target.name);
    target.content = std::move(previous);
    resetMixer();
    resetPlugins();
    return {};
}

bool Session::renameTrackAlternative(const juce::Uuid& id, const juce::String& input)
{
    const std::scoped_lock guard(mutex);
    const auto track = findTrack(state, id);
    const auto name = input.trim();
    const auto found = state.trackAlternatives.find(id);
    auto choices = found == state.trackAlternatives.end() ? TrackAlternatives{} : found->second;
    if (!takes.empty() || track == state.tracks.end() || track->isGroup || !takeAlternativeName(choices, name)) return false;
    choices.activeName = name;
    checkpoint();
    state.trackAlternatives.insert_or_assign(id, std::move(choices));
    return true;
}

bool Session::removeTrackAlternative(const juce::Uuid& id, size_t option)
{
    const std::scoped_lock guard(mutex);
    const auto choices = state.trackAlternatives.find(id);
    if (!takes.empty() || choices == state.trackAlternatives.end() || option >= choices->second.stored.size() ||
        !choices->second.stored[option].compGroup.isNull()) return false;
    checkpoint();
    choices->second.stored.erase(choices->second.stored.begin() + static_cast<std::ptrdiff_t>(option));
    return true;
}

juce::String Session::saveLinkedComp(const juce::Uuid& id, const juce::String& input)
{
    const std::scoped_lock guard(mutex);
    const auto rows = linkedCompRows(state, id);
    if (!takes.empty() || rows.size() < 2)
        return "Choose a track in a linked edit group with at least two tracks.";
    const auto name = input.trim();
    auto alternatives = state.trackAlternatives;
    for (const auto row : rows)
    {
        const auto& track = state.tracks[static_cast<size_t>(row)];
        if (!mayChangeMainLane(state, row)) return "Unlock all tracks and main-lane clips in the linked edit group.";
        auto& choices = alternatives[track.id];
        if (choices.stored.size() >= TrackAlternatives::maximumStored || !takeAlternativeName(choices, name))
            return "Choose a unique name or remove an existing version if a linked track is full.";
        choices.stored.push_back({name, captureMainLane(state, row), track.editGroup});
    }
    checkpoint();
    state.trackAlternatives.swap(alternatives);
    return {};
}

juce::String Session::recallLinkedComp(const juce::Uuid& id, const juce::String& name)
{
    const std::scoped_lock guard(mutex);
    const auto rows = linkedCompRows(state, id);
    if (!takes.empty() || rows.size() < 2)
        return "Choose a track in a linked edit group with at least two tracks.";
    const auto group = state.tracks[static_cast<size_t>(rows.front())].editGroup;
    const auto savedTracks = std::count_if(state.trackAlternatives.begin(), state.trackAlternatives.end(), [&](const auto& item) {
        return findLinkedComp(state, item.first, group, name) != nullptr;
    });
    if (savedTracks != static_cast<std::ptrdiff_t>(rows.size()))
        return "This version was saved with different linked tracks.";
    auto audio = state.clips;
    for (const auto row : rows)
    {
        const auto& track = state.tracks[static_cast<size_t>(row)];
        if (!mayChangeMainLane(state, row)) return "Unlock all tracks and main-lane clips in the linked edit group.";
        const auto* target = findLinkedComp(state, track.id, group, name);
        if (!target) return "This version was saved with different linked tracks.";
        std::erase_if(audio, [&](const Clip& clip) { return clip.track == row && clip.lane == 0; });
        for (auto clip : target->content->audio)
        {
            clip.track = row;
            audio.push_back(std::move(clip));
        }
    }
    checkpoint();
    state.clips.swap(audio);
    resetMixer();
    resetPlugins();
    return {};
}

bool Session::removeLinkedComp(const juce::Uuid& id, size_t option)
{
    const std::scoped_lock guard(mutex);
    const auto choices = state.trackAlternatives.find(id);
    if (!takes.empty() || choices == state.trackAlternatives.end() || option >= choices->second.stored.size()) return false;
    const auto selected = choices->second.stored[option];
    if (selected.compGroup.isNull()) return false;
    checkpoint();
    for (auto& [track, alternatives] : state.trackAlternatives)
        std::erase_if(alternatives.stored, [&](const auto& item) {
            return item.compGroup == selected.compGroup && item.name.equalsIgnoreCase(selected.name);
        });
    return true;
}
