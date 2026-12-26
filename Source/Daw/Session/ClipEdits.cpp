#include "../Session.h"
#include "../ClipAutomation.h"
#include "../AudioZeroCrossing.h"
#include "../ClipLauncher.h"
#include "../Mixer.h"
#include "../EditLockChecks.h"
#include "../PluginHost.h"

#include <map>
#include <new>

namespace
{
bool canSplitStereo(const Arrangement& project, int index, bool keepSource)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())) ||
        project.tracks.size() + (keepSource ? 2u : 1u) > 64)
        return false;
    const auto& track = project.tracks[static_cast<size_t>(index)];
    return track.acceptsAudio() && !track.frozen && !project.trackAlternatives.contains(track.id) &&
        std::any_of(project.clips.begin(), project.clips.end(), [index](const Clip& clip) {
        return clip.track == index && clip.source->channels() == 2 && !clip.source->disk;
    });
}
}

bool Session::canSplitStereoTrack(int index, bool keepSource) const
{
    const std::scoped_lock guard(mutex);
    return takes.empty() && canSplitStereo(state, index, keepSource) && studio::mayRemoveTrackContent(state, index);
}

juce::String Session::splitStereoTrack(int index, bool keepSource, bool& insertsNeedReload) try
{
    insertsNeedReload = false;
    std::unique_lock guard(mutex);
    if (!takes.empty() || !canSplitStereo(state, index, keepSource) || !studio::mayRemoveTrackContent(state, index))
        return "Select an unfrozen track with stereo audio and room for the mono tracks.";
    auto updated = state;
    auto available = availableMemory();
    const auto pluginRate = rate;
    guard.unlock();

    const auto first = index + static_cast<int>(keepSource);
    const auto added = 1 + static_cast<int>(keepSource);
    std::map<const AudioSource*, std::array<std::shared_ptr<const AudioSource>, 2>> monoSources;
    const auto monoChannel = [&](const std::shared_ptr<const AudioSource>& source, size_t side) -> std::shared_ptr<const AudioSource> {
        if (source->channels() == 1) return source;
        if (source->disk) return {};
        auto& result = monoSources[source.get()][side];
        if (result) return result;
        const auto frames = source->samples.getNumSamples();
        available -= static_cast<int64_t>(frames) * sizeof(float);
        if (available < 0) return {};
        auto mono = std::make_shared<AudioSource>();
        mono->name = source->name + (side == 0 ? " L" : " R");
        for (const auto* edit : {" (Pitch Corrected)", " (Spectral repair)"})
            if (source->name.endsWith(edit))
                mono->name = source->name.upToLastOccurrenceOf(edit, false, false) + (side == 0 ? " L" : " R") + edit;
        mono->rate = source->rate;
        mono->samples.setSize(1, frames);
        mono->samples.copyFrom(0, 0, source->samples, static_cast<int>(side), 0, frames);
        buildPeaks(*mono);
        result = std::move(mono);
        return result;
    };
    const auto splitAudio = [&](const auto& self, Clip& clip, size_t side) -> bool {
        const auto history = clip.hasProcessHistory() ? clip.processHistory : nullptr;
        clip.source = monoChannel(clip.source, side);
        if (!clip.source) return false;
        if (history && history->rendered != clip.source->id)
        {
            auto original = monoChannel(history->original, side);
            if (!original) return false;
            clip.processHistory = std::make_shared<const studio::ClipProcessHistory>(
                studio::ClipProcessHistory{std::move(original), clip.source->id, history->steps});
        }
        else clip.processHistory = history;
        if (clip.offlineFx)
        {
            auto fx = std::make_shared<OfflineFxTake>(*clip.offlineFx);
            if (!self(self, fx->dry, side)) return false;
            if (fx->beforeEdit && !(fx->beforeEdit = monoChannel(fx->beforeEdit, side))) return false;
            clip.offlineFx = std::move(fx);
        }
        if (clip.compound)
        {
            auto compound = std::make_shared<CompoundAudioClip>(*clip.compound);
            for (auto& event : compound->events)
                if (!self(self, event, side)) return false;
            clip.compound = std::move(compound);
        }
        return true;
    };
    std::vector<Clip> clips;
    for (auto clip : updated.clips)
    {
        if (clip.track != index)
        {
            if (clip.track > index) clip.track += added;
            clips.push_back(std::move(clip));
            continue;
        }
        if (keepSource) clips.push_back(clip);
        for (size_t side = 0; side < 2; ++side)
        {
            auto channel = clip;
            channel.track = first + static_cast<int>(side);
            if (!splitAudio(splitAudio, channel, side)) return "There is not enough audio memory to split this track.";
            clips.push_back(std::move(channel));
        }
    }

    const auto original = updated.tracks[static_cast<size_t>(index)];
    std::array<Track, 2> tracks {original, original};
    constexpr auto balance = static_cast<size_t>(AutomationParameter::balance);
    for (size_t side = 0; side < tracks.size(); ++side)
    {
        auto& track = tracks[side];
        studio::limitHostMacrosToPatch(track);
        track.id = juce::Uuid();
        for (auto& slot : track.plugins) slot.id = juce::Uuid{};
        studio::remapLocalHostMacros(track, original);
        track.name = original.name.substring(0, 118) + (side == 0 ? " L" : " R");
        track.mix.pan = side == 0 ? -1.0f : 1.0f;
        track.automation[balance].clear();
        track.automationLanes[balance] = {};
        if (track.automationVisibility) *track.automationVisibility &= ~automationLaneBit(AutomationParameter::balance);
        track.hiddenAutomationLanes &= ~automationLaneBit(AutomationParameter::balance);
        if (original.usesInputPair()) track.inputChannel += static_cast<int>(side);
        track.stereoInput = track.duplicateInput = false;
        insertsNeedReload |= !PluginRuntime::cloneTrackPlugins(track, pluginRate);
    }
    for (auto& group : updated.vcaGroups)
        if (group.members.contains(original.id))
        {
            for (const auto& replacement : tracks) group.members.insert(replacement.id);
            if (!keepSource) group.members.erase(original.id);
        }
    if (keepSource)
        updated.tracks[static_cast<size_t>(index)].mix.muted = true;
    else
    {
        studio::removeLauncherTrack(updated, original.id);
        if (updated.hardwareInsert.track == original.id) updated.hardwareInsert = {};
        updated.tracks.erase(updated.tracks.begin() + index);
        // A sidechain accepts one source. Keep it connected to the left replacement.
        const auto reconnect = [&](Track& target) {
            if (target.dynamicsKey == original.id) target.dynamicsKey = tracks.front().id;
            for (auto& slot : target.plugins)
                if (slot.sidechainSource == original.id) slot.sidechainSource = tracks.front().id;
        };
        for (auto& target : updated.tracks) reconnect(target);
        reconnect(updated.master);
    }
    updated.tracks.insert(updated.tracks.begin() + first, std::make_move_iterator(tracks.begin()), std::make_move_iterator(tracks.end()));
    updated.clips = std::move(clips);

    guard.lock();
    if (!takes.empty() || state.revision != updated.revision) return "The project changed before the stereo track could be split.";
    checkpoint();
    updated.revision = state.revision;
    state = std::move(updated);
    if (auditionTrack > index) auditionTrack += added;
    else if (auditionTrack == index && !keepSource) auditionTrack = -1;
    resetMixer();
    return {};
}
catch (const std::bad_alloc&)
{
    return "There is not enough audio memory to split this track.";
}

void Session::edit(int index, const Clip& clip, bool undoable)
{
    editClips({{index, clip}}, undoable);
}

void Session::remove(int index)
{
    removeClips({index}, RippleMode::off);
}

int Session::split(int index, double at, const std::vector<int>& selection, bool zeroCrossing,
                   std::optional<double>* snappedBoundary)
{
    if (snappedBoundary) snappedBoundary->reset();
    std::unique_lock guard(mutex);
    if (!takes.empty() || !editableClip(index, true))
        return -1;
    const auto anchor = state.clips[static_cast<size_t>(index)];
    if (!std::isfinite(at) || (selection.size() < 2 && (at <= anchor.start || at >= anchor.end())))
        return -1;
    auto linked = linkedAudioClips(state, index, false);
    for (const auto selected : selection)
        if (editableClip(selected, true))
        {
            const auto peers = linkedAudioClips(state, selected, false);
            linked.insert(linked.end(), peers.begin(), peers.end());
        }
        else
            return -1;
    std::optional<double> crossing;
    if (zeroCrossing && at > anchor.start && at < anchor.end())
    {
        TimeRange allowed {anchor.start + 1.e-9, anchor.end() - 1.e-9};
        for (const auto i : linked)
        {
            const auto& clip = state.clips[static_cast<size_t>(i)];
            if (at <= clip.start) allowed.end = std::min(allowed.end, clip.start);
            else if (at >= clip.end()) allowed.start = std::max(allowed.start, clip.end());
            else
            {
                allowed.start = std::max(allowed.start, clip.start + 1.e-9);
                allowed.end = std::min(allowed.end, clip.end() - 1.e-9);
            }
        }
        const auto revision = state.revision;
        const auto bpm = state.bpm;
        const auto signature = state.signature;
        const auto changes = state.tempoChanges;
        guard.unlock();
        crossing = studio::nearestClipZeroCrossing(anchor, at, allowed, {bpm, signature, changes});
        guard.lock();
        if (!takes.empty() || state.revision != revision) return -1;
        if (crossing) at = *crossing;
    }
    std::vector<bool> splitAt(state.clips.size());
    for (const auto i : linked)
    {
        const auto& clip = state.clips[static_cast<size_t>(i)];
        if (at <= clip.start || at >= clip.end()) continue;
        if (!editableClip(i, true)) return -1;
        splitAt[static_cast<size_t>(i)] = true;
    }
    auto selected = -1;
    std::vector<Clip> updated;
    updated.reserve(state.clips.size() + linked.size());
    for (size_t i = 0; i < state.clips.size(); ++i)
    {
        const auto& clip = state.clips[i];
        if (!splitAt[i])
        {
            updated.push_back(clip);
            continue;
        }
        updated.push_back(clip.section(clip.start, at, state.timing()));
        if (static_cast<int>(i) == index || selected < 0) selected = static_cast<int>(updated.size());
        updated.push_back(clip.section(at, clip.end(), state.timing()));
    }
    if (selected < 0)
        return -1;
    checkpoint();
    state.clips.swap(updated);
    if (snappedBoundary) *snappedBoundary = crossing;
    return selected;
}

int Session::duplicate(int index)
{
    return repeatClip(index, 1);
}

int Session::repeatClip(int index, int additionalCopies)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !juce::isPositiveAndBelow(index, static_cast<int>(state.clips.size())) ||
        additionalCopies < 1 || additionalCopies > maxClipRepeats)
        return -1;
    const auto original = state.clips[static_cast<size_t>(index)];
    const auto& track = state.tracks[static_cast<size_t>(original.track)];
    if (track.frozen || track.editLock != EditLock::none) return -1;
    const auto length = original.duration();
    if (original.start + (additionalCopies + 1) * length > maxTime)
        return -1;
    std::vector<studio::ClipAutomationTransfer> transfers;
    if (followClipAutomation)
    {
        const auto span = studio::clipAutomationSpan(state, original);
        for (int i = 1; i <= additionalCopies; ++i)
            transfers.push_back({span.track, span.interval, i * length, false, true});
    }
    auto automation = studio::stageClipAutomation(state, transfers);
    if (!automation) return -1;
    state.clips.reserve(state.clips.size() + static_cast<size_t>(additionalCopies));
    checkpoint();
    automationFollowNotice |= studio::applyClipAutomation(state, std::move(*automation));
    for (int i = 1; i <= additionalCopies; ++i)
    {
        auto copy = original;
        copy.start += i * length;
        copy.clipGroup = juce::Uuid::null();
        copy.editLock = EditLock::none;
        state.clips.push_back(std::move(copy));
    }
    return static_cast<int>(state.clips.size()) - 1;
}
