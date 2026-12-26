#include "../Session.h"
#include "../Mixer.h"
#include "../EditLockChecks.h"
#include "../PerformanceTempo.h"
#include "../PluginHost.h"
#include "SessionDetail.h"
#include "../SidechainRouting.h"

#include <set>

using SessionDetail::fitsTempoMap;

void Session::setTempo(double bpm)
{
    const std::scoped_lock guard(mutex);
    if (takes.empty() && bpm >= 30 && bpm <= 300 && state.bpm != bpm &&
        fitsTempoMap(state, {bpm, state.signature, state.tempoChanges}))
    {
        checkpoint();
        state.bpm = bpm;
        if (looperOnly) ++looperSettingsRevision;
        if (!state.midiClips.empty())
        {
            mixer->resetMidi();
            resetPlugins();
        }
    }
}

void Session::setTimeSignature(TimeSignature signature)
{
    const std::scoped_lock guard(mutex);
    if (takes.empty() && signature.isValid() && signature != state.signature &&
        fitsTempoMap(state, {state.bpm, signature, state.tempoChanges}))
    {
        checkpoint();
        state.signature = signature;
        if (looperOnly) ++looperSettingsRevision;
        if (!state.tempoChanges.empty())
        {
            mixer->reset();
            resetPlugins();
        }
    }
}

bool Session::setTempoChange(int bar, std::optional<TempoChange> change)
{
    if (bar < 1 || bar > 40000 || (change && (!std::isfinite(change->bpm) ||
        change->bpm < 30 || change->bpm > 300 || !change->meter.isValid() || !change->overrides.valid())))
        return false;
    const std::scoped_lock guard(mutex);
    if (!takes.empty()) return false;
    auto edited = state.tempoChanges;
    const auto at = std::lower_bound(edited.begin(), edited.end(), bar,
        [](const TempoChange& item, int number) { return item.bar < number; });
    const auto existing = at != edited.end() && at->bar == bar;
    if (change)
    {
        change->bar = bar;
        if (existing) *at = *change;
        else
        {
            if (at != edited.begin() && std::prev(at)->overrides.endBpm != 0)
                std::prev(at)->overrides.endBpm = state.timing().bpmAtTime(state.timing().timeAtBar(bar));
            edited.insert(at, *change);
        }
    }
    else if (existing)
    {
        const auto removedLast = std::next(at) == edited.end();
        edited.erase(at);
        if (removedLast && !edited.empty())
            edited.back().overrides.endBpm = 0;
    }
    return applyTempoChanges(std::move(edited));
}

juce::String Session::applyPerformanceTempo(int reference, uint64_t revision,
                                          std::span<const PerformanceDownbeat> downbeats)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != revision) return "The project changed while setting its tempo.";
    if (!juce::isPositiveAndBelow(reference, static_cast<int>(state.clips.size())))
        return "Select one regular audio clip to map its tempo.";
    const auto& clip = state.clips[static_cast<size_t>(reference)];
    if (!clip.validSourceBounds() || clip.compound || clip.loop)
        return "Select one regular audio clip to map its tempo.";
    for (const auto& anchor : downbeats)
        if (anchor.seconds < clip.start - 1.0e-6 || anchor.seconds > clip.end() + 1.0e-6)
            return "Mark downbeats within the reference clip.";
    std::vector<TempoChange> changes;
    if (const auto error = fitPerformanceTempo(state.timing(), downbeats, changes); error.isNotEmpty()) return error;
    if (changes == state.tempoChanges) return {};
    return applyTempoChanges(std::move(changes)) ? juce::String{} : juce::String("The tempo map exceeds the project limits.");
}

bool Session::splitOverrideSection(int bar)
{
    if (bar < 2 || bar > 40000)
        return false;
    const std::scoped_lock guard(mutex);
    if (!takes.empty()) return false;
    auto edited = state.tempoChanges;
    const auto next = std::lower_bound(edited.begin(), edited.end(), bar,
        [](const TempoChange& item, int number) { return item.bar < number; });
    if (next != edited.end() && next->bar == bar) return false;
    auto section = next == edited.begin() ? TempoChange::inherited(bar) : *std::prev(next);
    section.bar = bar;
    if (section.overrides.endBpm != 0)
    {
        const auto timing = state.timing();
        section.bpm = timing.bpmAtTime(timing.timeAtBar(bar));
        section.overrides.inheritTempo = false;
        std::prev(next)->overrides.endBpm = section.bpm;
    }
    edited.insert(next, section);
    return applyTempoChanges(std::move(edited));
}

bool Session::applyTempoChanges(std::vector<TempoChange> edited)
{
    if (edited == state.tempoChanges || edited.size() > 128 ||
        (!edited.empty() && edited.back().overrides.endBpm != 0) ||
        !fitsTempoMap(state, {state.bpm, state.signature, edited}))
        return false;
    checkpoint();
    state.tempoChanges = std::move(edited);
    mixer->reset();
    resetPlugins();
    return true;
}

void Session::setClick(bool enabled)
{
    const std::scoped_lock guard(mutex);
    if (looperOnly && click != enabled) ++looperSettingsRevision;
    click = enabled;
    looperClickSuppressed = false;
}

bool Session::clickEnabled() const
{
    const std::scoped_lock guard(mutex);
    return click && !looperClickSuppressed;
}

void Session::setClickSettings(ClickSettings settings)
{
    if (!juce::isPositiveAndBelow(settings.sound, static_cast<int>(ClickSettings::sounds.size())) ||
        settings.volume < 0 || settings.volume > 100)
        return;
    const std::scoped_lock guard(mutex);
    if (looperOnly && clickSettings != settings) ++looperSettingsRevision;
    clickSettings = settings;
}

ClickSettings Session::getClickSettings() const
{
    const std::scoped_lock guard(mutex);
    return clickSettings;
}

int Session::countInBeats() const
{
    const std::scoped_lock guard(mutex);
    return static_cast<int>(std::ceil((countInRemaining - 0.5) / (countInTempo.meter.beatSeconds(countInTempo.bpm) * rate)));
}

bool Session::applyProjectEdits(const ProjectEdits& edits)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || edits.revision != state.revision || !edits.hasActions()) return false;
    std::bitset<64> removed;
    for (const auto row : edits.trackRemovals)
    {
        if (!juce::isPositiveAndBelow(row, static_cast<int>(state.tracks.size())) || removed.test(row) ||
            !studio::mayRemoveTrackContent(state, row)) return false;
        removed.set(row);
    }
    if (state.tracks.size() - removed.count() + edits.audioTracks.size() > 64) return false;
    if (edits.tempo && (!std::isfinite(*edits.tempo) || *edits.tempo < 30 || *edits.tempo > 300 ||
        !fitsTempoMap(state, {*edits.tempo, state.signature, state.tempoChanges}))) return false;
    if (std::any_of(edits.audioTracks.begin(), edits.audioTracks.end(),
        [](const auto& name) { return name.length() > 120; })) return false;

    std::vector<std::pair<int, int>> moves;
    std::vector<int> order;
    for (int i = 0; i < static_cast<int>(state.tracks.size()); ++i) order.push_back(i);
    for (const auto& [track, distance] : edits.trackMoves)
    {
        const auto it = std::find(order.begin(), order.end(), track);
        if (it == order.end() || distance == 0 || distance < -63 || distance > 63) return false;
        const auto from = static_cast<int>(it - order.begin());
        const auto to = from + distance;
        if (!juce::isPositiveAndBelow(to, static_cast<int>(order.size()))) return false;
        const auto first = order.begin() + std::min(from, to), last = order.begin() + std::max(from, to) + 1;
        if (std::any_of(first, last, [&](int entry) { return state.tracks[static_cast<size_t>(entry)].editLock != EditLock::none; }))
            return false;
        std::rotate(first, order.begin() + (from < to ? from + 1 : from), last);
        moves.emplace_back(from, to);
    }
    if (!edits.changesProject()) return true;

    std::set<int> arrangedTracks;
    constexpr auto gainLane = static_cast<size_t>(AutomationParameter::gain);
    for (const auto& edit : edits.arrangementGains)
    {
        if (!juce::isPositiveAndBelow(edit.track, static_cast<int>(state.tracks.size())) ||
            !canArrangeTrack(state.tracks[static_cast<size_t>(edit.track)]) || !arrangedTracks.insert(edit.track).second ||
            edit.visible > allAutomationLaneBits || edit.points.empty() || edit.points.size() > 1024)
            return false;
        double previous = -1;
        for (const auto& point : edit.points)
        {
            if (!std::isfinite(point.time) || point.time < 0 || point.time <= previous || point.time > maxTime ||
                !std::isfinite(point.value) || point.value < 0 || point.value > automationFields[gainLane].high)
                return false;
            previous = point.time;
        }
    }
    if (state.markers.size() + edits.songSections.size() > 256) return false;
    double lastEnd = 0;
    for (const auto& section : edits.songSections)
    {
        if (section.name.trim().isEmpty() || section.name.length() > 96 || !section.end ||
            !std::isfinite(section.time) || !std::isfinite(*section.end) || section.time < lastEnd ||
            *section.end <= section.time || *section.end > maxTime)
            return false;
        lastEnd = *section.end;
    }

    for (const auto& edit : edits.mixes)
    {
        if (edit.track != -1 && !juce::isPositiveAndBelow(edit.track, static_cast<int>(state.tracks.size())))
            return false;
        const auto& mix = edit.track == -1 ? state.master.mix : state.tracks[static_cast<size_t>(edit.track)].mix;
        if (!std::isfinite(edit.gain) || !std::isfinite(edit.pan) ||
            (edit.gain != mix.gain && (edit.gain < 0 || edit.gain > juce::Decibels::decibelsToGain(6.0f))) ||
            (edit.pan != mix.pan && (edit.pan < -1 || edit.pan > 1)) || (edit.track < 0 && edit.solo))
            return false;
    }
    for (const auto& edit : edits.clips)
    {
        if (!editableClip(edit.clip))
            return false;
        const auto& clip = state.clips[static_cast<size_t>(edit.clip)];
        if (clip.lane != 0 || !std::isfinite(edit.fadeIn) || !std::isfinite(edit.fadeOut) ||
            edit.fadeIn < 0 || edit.fadeOut < 0 ||
            (edit.fadeIn != clip.fadeIn && edit.fadeIn > clip.duration()) ||
            (edit.fadeOut != clip.fadeOut && edit.fadeOut > clip.duration()))
            return false;
    }
    for (const auto& [index, muted] : edits.midiMutes)
        if (!juce::isPositiveAndBelow(index, static_cast<int>(state.midiClips.size())))
            return false;

    const auto channelFor = [&](int index) -> Track* {
        if (index == -1) return &state.master;
        return juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size())) ? &state.tracks[static_cast<size_t>(index)] : nullptr;
    };
    std::set<int> changedChains;
    auto routedTracks = edits.insertChains.empty() ? std::vector<Track>{} : state.tracks;
    auto routedMaster = state.master;
    for (const auto& edit : edits.insertChains)
    {
        const auto* channel = channelFor(edit.track);
        if (!channel || channel->id != edit.channel || channel->frozen || channel->editLock != EditLock::none ||
            channel->plugins != edit.before || edit.after.size() > PluginRuntime::maxSlots || !changedChains.insert(edit.track).second ||
            std::any_of(edit.pluginVersions.begin(), edit.pluginVersions.end(), [](const auto& version) {
                return !version.first || version.first->changes() != version.second;
            })) return false;
        auto updated = *channel;
        updated.plugins = edit.after;
        if (edit.enableEffects) updated.mix.effectsEnabled = true;
        if (PluginRuntime::chainLatency(updated) > std::max(PluginRuntime::chainLatency(*channel), PluginRuntime::maxChainLatency))
            return false;
        (edit.track < 0 ? routedMaster : routedTracks[static_cast<size_t>(edit.track)]) = std::move(updated);
    }
    if (!edits.insertChains.empty() && !studio::sidechainRoutingValid(routedTracks, routedMaster)) return false;

    checkpoint();
    for (const auto& edit : edits.arrangementGains)
    {
        auto& track = state.tracks[static_cast<size_t>(edit.track)];
        track.automation[gainLane] = edit.points;
        track.automationLanes[gainLane].shape = AutomationShape::smooth;
        track.mix.gainAutomationReference = 1;
        const auto bit = automationLaneBit(AutomationParameter::gain);
        track.automationVisibility = track.automationVisibility.value_or(edit.visible) | bit;
        track.hiddenAutomationLanes &= ~bit;
    }
    state.markers.insert(state.markers.end(), edits.songSections.begin(), edits.songSections.end());
    for (const auto& edit : edits.insertChains)
    {
        auto& channel = *channelFor(edit.track);
        auto updated = channel;
        updated.plugins = edit.after;
        if (edit.enableEffects) updated.mix.effectsEnabled = true;
        applyTrackSettings(channel, updated, true);
    }
    for (const auto& edit : edits.mixes)
    {
        auto& mix = edit.track == -1 ? state.master.mix : state.tracks[static_cast<size_t>(edit.track)].mix;
        if (edit.track == -1 && !mix.muted && edit.muted)
            mixer->clearOutput();
        mix.gain = edit.gain;
        mix.pan = edit.pan;
        mix.muted = edit.muted;
        mix.solo = edit.solo;
    }
    for (const auto& edit : edits.clips)
    {
        auto& clip = state.clips[static_cast<size_t>(edit.clip)];
        if (clip.fadeIn != edit.fadeIn)
        {
            clip.fadeIn = edit.fadeIn;
            clip.fadeInOffset = 0;
        }
        if (clip.fadeOut != edit.fadeOut)
        {
            clip.fadeOut = edit.fadeOut;
            clip.fadeOutOffset = 0;
        }
        clip.muted = edit.muted;
    }
    for (const auto& [index, muted] : edits.midiMutes)
        state.midiClips[static_cast<size_t>(index)].muted = muted;
    const auto tempoChanged = edits.tempo && *edits.tempo != state.bpm;
    if (tempoChanged) state.bpm = *edits.tempo;
    for (const auto& [from, to] : moves) moveTrackTo(from, to);
    if (removed.any())
        for (auto row = static_cast<int>(order.size()) - 1; row >= 0; --row)
            if (removed.test(order[static_cast<size_t>(row)])) removeTrackAt(row);
    for (const auto& name : edits.audioTracks)
    {
        appendTrack({}, false, false, false);
        if (name.isNotEmpty()) state.tracks.back().name = name;
    }
    if (!edits.audioTracks.empty())
        resetMixer();
    else if (!edits.midiMutes.empty() || (tempoChanged && !state.midiClips.empty()))
    {
        mixer->resetMidi();
        resetPlugins();
    }
    return true;
}

juce::String Session::projectMemo() const
{
    const std::scoped_lock guard(mutex);
    return memo;
}

SongMetadata Session::projectSongMetadata() const
{
    const std::scoped_lock guard(mutex);
    return projectMetadata;
}

uint64_t Session::projectSettingsRevision() const
{
    const std::scoped_lock guard(mutex);
    return settingsRevision;
}

bool Session::updateProjectSettings(const juce::String& text, bool clearHistory, std::optional<SongMetadata> metadata)
{
    const std::scoped_lock guard(mutex);
    const auto updated = text.substring(0, 4096);
    const auto clear = clearHistory && (!past.empty() || !future.empty());
    if (updated == memo && !clear && (!metadata || *metadata == projectMetadata))
        return false;
    memo = updated;
    if (metadata) projectMetadata = std::move(*metadata);
    if (clear)
    {
        past.clear();
        future.clear();
    }
    ++settingsRevision;
    return true;
}
