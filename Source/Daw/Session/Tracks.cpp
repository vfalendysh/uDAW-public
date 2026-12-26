#include "../EditLockChecks.h"
#include "../Session.h"
#include "../SidechainRouting.h"
#include "../ClipLauncher.h"
#include "../Mixer.h"
#include "SessionDetail.h"

using SessionDetail::nextTrackColour;

int Session::addTrack(juce::String inputDevice, bool midi, bool group, bool drums, int inputChannel, bool stereoInput,
                      bool duplicateInput, juce::String name)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.tracks.size() >= 64)
        return -1;
    checkpoint();
    const auto index = appendTrack(std::move(inputDevice), midi, group, drums);
    auto& track = state.tracks[static_cast<size_t>(index)];
    if (name.isNotEmpty()) track.name = name.substring(0, 120);
    if (track.inputDevice.isNotEmpty())
    {
        track.inputChannel = inputChannel;
        track.stereoInput = stereoInput;
        track.duplicateInput = stereoInput && duplicateInput;
    }
    resetMixer();
    return index;
}

int Session::appendTrack(juce::String inputDevice, bool midi, bool group, bool drums)
{
    const auto index = static_cast<int>(state.tracks.size());
    const auto colour = nextTrackColour(state.tracks);
    midi |= drums;
    state.tracks.push_back({juce::String(group ? "Group " : drums ? "Drums " : midi ? "Instrument " : "Audio ") + juce::String(index + 1),
                            {}, group || midi ? juce::String{} : std::move(inputDevice), 0, {}});
    auto& track = state.tracks.back();
    track.colourIndex = colour;
    track.isGroup = group;
    track.isMidi = midi && !group;
    if (group)
        track.badge = TrackBadge::effects;
    if (track.isMidi)
    {
        track.drumKit = drums;
        track.badge = drums ? TrackBadge::drums : TrackBadge::piano;
    }
    return index;
}

bool Session::setTrackOutput(const juce::Uuid& source, const juce::Uuid& group)
{
    const std::scoped_lock guard(mutex);
    const auto start = state.tracks.begin(), end = state.tracks.end();
    const auto track = std::find_if(start, end, [&](const Track& item) { return item.id == source; });
    if (!takes.empty() || track == end || track->isGroup || track->outputGroup == group)
        return false;
    if (!group.isNull() && std::none_of(start, end, [&](const Track& item) { return item.isGroup && item.id == group; }))
        return false;
    auto candidate = *track;
    candidate.outputGroup = group;
    if (!studio::sidechainRoutingValid(state.tracks, state.master, &candidate)) return false;
    checkpoint();
    track->outputGroup = group;
    return true;
}

bool Session::applyRoutingMatrix(std::span<const Track> edited, uint64_t expectedRevision)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || edited.size() != state.tracks.size()) return false;
    const auto bus = [&](const juce::Uuid& id) {
        return std::any_of(state.tracks.begin(), state.tracks.end(), [&](const auto& track) { return track.isGroup && track.id == id; });
    };
    bool changed = false;
    for (size_t i = 0; i < edited.size(); ++i)
    {
        const auto& update = edited[i];
        const auto& track = state.tracks[i];
        if (track.id != update.id || (!update.outputGroup.isNull() && (track.isGroup || !bus(update.outputGroup))) ||
            (track.frozen && update.dynamicsKey != track.dynamicsKey)) return false;
        if (!update.dynamicsKey.isNull() &&
            std::none_of(state.tracks.begin(), state.tracks.end(), [&](const auto& source) {
                return (source.acceptsAudio() || source.isGroup) && source.id != track.id && source.id == update.dynamicsKey;
            })) return false;
        for (size_t slot = 0; slot < update.sends.size(); ++slot)
        {
            const auto& send = update.sends[slot];
            if (send.bus.isNull()) continue;
            if (track.isGroup || !bus(send.bus) || !std::isfinite(send.gain) || send.gain < 0 || send.gain > 1 ||
                !juce::isPositiveAndBelow(static_cast<int>(send.point), BusSend::pointNames.size()) ||
                std::any_of(update.sends.begin(), update.sends.begin() + slot, [&](const auto& other) { return other.bus == send.bus; }))
                return false;
        }
        changed |= track.outputGroup != update.outputGroup || track.sends != update.sends || track.dynamicsKey != update.dynamicsKey;
    }
    if (!changed) return true;
    if (!studio::sidechainRoutingValid(edited, state.master)) return false;
    checkpoint();
    for (size_t i = 0; i < edited.size(); ++i)
    {
        auto& track = state.tracks[i];
        track.outputGroup = edited[i].outputGroup;
        track.dynamicsKey = edited[i].dynamicsKey;
        for (size_t slot = 0; slot < track.sends.size(); ++slot)
            track.sends[slot] = edited[i].sends[slot].bus.isNull() ? BusSend{} : edited[i].sends[slot];
    }
    return true;
}

bool Session::setCueMixes(std::span<const Track> edited, CueMasters masters, uint64_t expectedRevision)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision || edited.size() != state.tracks.size() ||
        std::any_of(masters.begin(), masters.end(), [](float gain) { return !std::isfinite(gain) || gain < 0 || gain > 1; }))
        return false;
    bool changed = masters != state.cueMasters;
    for (size_t i = 0; i < edited.size(); ++i)
    {
        const auto& track = state.tracks[i];
        const auto& draft = edited[i];
        if (track.id != draft.id || (track.isGroup && draft.cueSends != CueSends{}) ||
            std::any_of(draft.cueSends.begin(), draft.cueSends.end(), [](const auto& send) { return !send.valid(); }))
            return false;
        changed |= track.cueSends != draft.cueSends;
    }
    if (!changed) return true;
    checkpoint();
    state.cueMasters = masters;
    for (size_t i = 0; i < edited.size(); ++i) state.tracks[i].cueSends = edited[i].cueSends;
    return true;
}

bool Session::setOutputControl(OutputControl control, uint64_t expectedRevision)
{
    if (!control.valid()) return false;
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != expectedRevision) return false;
    if (state.outputControl == control) return true;
    checkpoint();
    state.outputControl = std::move(control);
    return true;
}

int Session::addSynthTrack(double start, juce::String name)
{
    if (!std::isfinite(start))
        return -1;
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.tracks.size() >= 64 || state.midiClips.size() >= 4096)
        return -1;
    const auto timing = state.timing();
    const auto firstBar = timing.barAtTime(std::clamp(start, 0.0, maxTime));
    const auto length = timing.quarterAtBar(firstBar + 4) - timing.quarterAtBar(firstBar);
    const auto beat = std::clamp(timing.quarterAtTime(start), 0.0, timing.quarterAtTime(maxTime) - length);
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = length;
    pattern->notes.push_back({0, length, 48, 94, 1});
    const auto index = static_cast<int>(state.tracks.size());
    Track track;
    track.name = name.isEmpty() ? "Synth " + juce::String(index + 1) : name.substring(0, 120);
    track.colourIndex = nextTrackColour(state.tracks);
    track.badge = TrackBadge::synth;
    track.isMidi = true;
    track.synth = SynthSettings::preset(0);
    const auto id = track.id;
    checkpoint();
    state.tracks.push_back(std::move(track));
    state.midiClips.push_back({juce::Uuid{}, id, "Synth Tone", beat, length, std::move(pattern)});
    resetMixer();
    return index;
}

bool Session::removeTrack(int index)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size())) ||
        !studio::mayRemoveTrackContent(state, index))
        return false;
    checkpoint();
    removeTrackAt(index);
    return true;
}

void Session::removeTrackAt(int index)
{
    const auto id = state.tracks[static_cast<size_t>(index)].id;
    state.trackAlternatives.erase(id);
    if (state.hardwareInsert.track == id) state.hardwareInsert = {};
    for (auto& group : state.vcaGroups) group.members.erase(id);
    studio::removeLauncherTrack(state, id);
    for (auto& track : state.tracks)
    {
        if (track.outputGroup == id)
            track.outputGroup = juce::Uuid::null();
        if (track.dynamicsKey == id)
            track.dynamicsKey = juce::Uuid::null();
        for (auto& send : track.sends)
            if (send.bus == id) send = {};
    }
    std::erase_if(state.midiClips, [&](const MidiClip& clip) { return clip.track == id; });
    std::erase_if(state.clips, [index](const Clip& clip) { return clip.track == index; });
    for (auto& clip : state.clips)
        if (clip.track > index)
            --clip.track;
    state.tracks.erase(state.tracks.begin() + index);
    mixer->removeTrack(index);
    if (auditionTrack == index) auditionTrack = -1;
    else if (auditionTrack > index) --auditionTrack;
    mixer->setAudition(auditionTrack, auditionLane);
}

bool Session::moveTrack(int from, int to)
{
    const std::scoped_lock guard(mutex);
    const auto count = static_cast<int>(state.tracks.size());
    if (!takes.empty() || from == to || !juce::isPositiveAndBelow(from, count) || !juce::isPositiveAndBelow(to, count))
        return false;
    if (std::any_of(state.tracks.begin() + std::min(from, to), state.tracks.begin() + std::max(from, to) + 1,
        [](const auto& track) { return track.editLock != EditLock::none; })) return false;
    checkpoint();
    moveTrackTo(from, to);
    return true;
}

void Session::moveTrackTo(int from, int to)
{
    const auto first = std::min(from, to);
    const auto last = std::max(from, to);
    std::rotate(state.tracks.begin() + first, state.tracks.begin() + (from < to ? from + 1 : from),
                state.tracks.begin() + last + 1);
    for (auto& clip : state.clips)
    {
        if (clip.track == from) clip.track = to;
        else if (clip.track >= first && clip.track <= last) clip.track += from < to ? -1 : 1;
    }
    mixer->moveTrack(from, to);
    auditionTrack = -1;
    mixer->setAudition(-1, 0);
}

void Session::renameTrack(int index, const juce::String& name, std::optional<juce::Uuid> expectedTrack)
{
    const auto cleaned = name.trim().substring(0, 120);
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || cleaned.isEmpty() || !juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size())))
        return;
    auto& track = state.tracks[static_cast<size_t>(index)];
    if ((!expectedTrack || track.id == *expectedTrack) && track.name != cleaned)
    {
        checkpoint();
        track.name = cleaned;
    }
}

void Session::setTrackBadge(int index, TrackBadge badge)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size())) ||
        !juce::isPositiveAndBelow(static_cast<int>(badge), static_cast<int>(TrackBadge::count)))
        return;
    auto& track = state.tracks[static_cast<size_t>(index)];
    if (track.badge != badge)
    {
        checkpoint();
        track.badge = badge;
    }
}

void Session::setTrackColour(int index, int preset)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size())) ||
        preset < -1 || preset >= Track::colourPresets)
        return;
    auto& track = state.tracks[static_cast<size_t>(index)];
    if (track.colourPreset != preset)
    {
        checkpoint();
        track.colourPreset = preset;
    }
}

void Session::setTrackInput(int index, const juce::String& device, int channel, bool stereo)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size())) ||
        !juce::isPositiveAndBelow(channel, stereo ? 255 : 256))
        return;
    auto& track = state.tracks[static_cast<size_t>(index)];
    if (track.isGroup) return;
    stereo = stereo && !track.isMidi;
    if (track.hasInternalInput() || track.inputDevice != device || track.inputChannel != channel || track.stereoInput != stereo || track.duplicateInput)
    {
        checkpoint();
        track.inputDevice = device;
        track.internalInputSource = juce::Uuid::null();
        track.inputChannel = channel;
        track.stereoInput = stereo;
        track.duplicateInput = false;
    }
}

bool Session::toggleTrackMonitoring(int index)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size())))
        return false;
    auto& track = state.tracks[static_cast<size_t>(index)];
    if (!track.acceptsAudio() || track.frozen || track.hasInternalInput())
        return false;
    checkpoint();
    track.monitor = !track.monitor;
    return true;
}
