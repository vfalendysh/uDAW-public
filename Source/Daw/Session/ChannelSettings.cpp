#include "../Session.h"
#include "../Mixer.h"
#include "../PluginHost.h"
#include "../SidechainRouting.h"
#include "../AutomationTargets.h"
#include "SessionDetail.h"
#include "../InternalRecording.h"

using SessionDetail::sameChannelSettings;
using SessionDetail::nextTrackColour;

bool Session::setPluginTimelineLane(const PluginLaneKey& key, const PluginTimelineLane* lane, uint64_t expectedRevision)
{
    if (lane && (!lane->valid() || lane->id != key.parameter)) return false;
    const std::scoped_lock lock(mutex);
    if (!takes.empty() || state.revision != expectedRevision) return false;
    auto* slot = studio::resolvePluginAutomation(state, key);
    if (!slot) return false;
    auto& visible = slot->timelineLanes;
    const auto previous = std::find_if(visible.begin(), visible.end(), [&](const auto& item) { return item.id == key.parameter; });
    if (lane)
    {
        if (previous != visible.end())
        {
            if (!previous->visible)
            {
                checkpoint();
                previous->visible = true;
            }
            return true;
        }
        const auto retained = std::any_of(slot->automation.begin(), slot->automation.end(),
            [&](const PluginAutomation& curve) { return curve.id == key.parameter; });
        if (visible.size() >= PluginAutomation::maxLanes ||
            (!retained && (!slot->live || !slot->live->hasAutomationParameter(key.parameter)))) return false;
        checkpoint();
        visible.push_back(*lane);
    }
    else if (previous != visible.end() && previous->visible)
    {
        checkpoint();
        previous->visible = false;
    }
    return true;
}

bool Session::removePluginTimelineLane(const PluginLaneKey& key, uint64_t expectedRevision)
{
    const std::scoped_lock lock(mutex);
    if (!takes.empty() || state.revision != expectedRevision) return false;
    const auto address = studio::locatePluginAutomation(state, key);
    auto* track = studio::automationTrack(state, address.track);
    if (!track || track->frozen || preventsEdit(track->editLock, false)) return false;
    auto* slot = pluginAutomationSlot(*track, address.insert);
    if (!slot || std::none_of(slot->timelineLanes.begin(), slot->timelineLanes.end(),
                              [&](const auto& item) { return item.id == key.parameter; })) return false;
    checkpoint();
    std::erase_if(slot->timelineLanes, [&](const auto& item) { return item.id == key.parameter; });
    std::erase_if(slot->automation, [&](const auto& item) { return item.id == key.parameter; });
    return true;
}

bool Session::setPluginEnvelope(const PluginLaneKey& key, std::optional<PluginAutomation> curve, uint64_t expectedRevision)
{
    if (curve && (!curve->valid() || curve->id != key.parameter)) return false;
    const std::scoped_lock lock(mutex);
    if (!takes.empty() || state.revision != expectedRevision) return false;
    const auto address = studio::locatePluginAutomation(state, key);
    auto* track = studio::automationTrack(state, address.track);
    if (!track || track->frozen || preventsEdit(track->editLock, false)) return false;
    auto* slot = pluginAutomationSlot(*track, address.insert);
    if (!slot || (curve && (!slot->live || !slot->live->hasAutomationParameter(key.parameter)))) return false;
    auto& curves = slot->automation;
    const auto previous = std::find_if(curves.begin(), curves.end(), [&](const auto& item) { return item.id == key.parameter; });
    if (curve && previous == curves.end())
    {
        if (curves.size() >= PluginAutomation::maxLanes) return false;
        checkpoint();
        curves.push_back(std::move(*curve));
    }
    else if (previous != curves.end() && (!curve || *curve != *previous))
    {
        checkpoint();
        if (curve) *previous = std::move(*curve);
        else curves.erase(previous);
    }
    return true;
}

bool Session::setTrackSettings(int index, const Track& edited, bool preview)
{
    const auto name = edited.name.trim().substring(0, 120);
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || name.isEmpty() || !juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size())) ||
        !juce::isPositiveAndBelow(edited.inputChannel, edited.usesInputPair() ? 255 : 256) || edited.plugins.size() > PluginRuntime::maxSlots ||
        !std::isfinite(edited.recordingOffset) || std::abs(edited.recordingOffset) > 0.5 || !edited.mix.dynamics.isValid() ||
        !edited.midiProcessors.valid() || !studio::validScaleLock(edited.midiScaleLock) ||
        !juce::isPositiveAndBelow(static_cast<int>(edited.badge), static_cast<int>(TrackBadge::count)) ||
        !juce::isPositiveAndBelow(static_cast<int>(edited.inputEffect), static_cast<int>(InputEffect::count)))
        return false;
    if ((edited.synth && (!edited.synth->valid() || edited.instrument || edited.drumKit)) || (edited.drumKit && edited.instrument) ||
        (edited.sampleInstrument && (!edited.sampleInstrument->valid() || edited.instrument || edited.synth || edited.drumKit)) ||
        (edited.guitarRig && !edited.guitarRig->valid()) || (edited.patchMacros && !edited.patchMacros->valid()) ||
        (edited.hostMacros && !edited.hostMacros->valid()) ||
        (edited.instrument && !validPluginAutomation(edited.instrument->automation)) ||
        std::any_of(edited.plugins.begin(), edited.plugins.end(), [](const auto& slot) { return !validPluginAutomation(slot.automation); }))
        return false;
    auto updated = edited;
    updated.name = name;
    auto& current = state.tracks[static_cast<size_t>(index)];
    updated.id = current.id;
    if (updated.hasInternalInput())
    {
        if (!current.acceptsAudio() || (updated.internalInputSource != current.internalInputSource &&
            studio::internalInputTrack(state.tracks, updated.internalInputSource) >= 0 &&
            studio::internalInputProblem(state.tracks, updated))) return false;
        updated.inputDevice.clear();
        updated.inputChannel = 0;
        updated.duplicateInput = false;
        updated.monitor = false;
    }
    if (!updated.dynamicsKey.isNull() && std::none_of(state.tracks.begin(), state.tracks.end(), [&](const Track& source) {
            return (source.acceptsAudio() || source.isGroup) && source.id != current.id && source.id == updated.dynamicsKey;
        }))
        return false;
    for (size_t slot = 0; slot < updated.sends.size(); ++slot)
    {
        auto& send = updated.sends[slot];
        if (send.bus.isNull()) { send = {}; continue; }
        if (current.isGroup || !std::isfinite(send.gain) || send.gain < 0 || send.gain > 1 ||
            !juce::isPositiveAndBelow(static_cast<int>(send.point), static_cast<int>(BusSend::pointNames.size())) ||
            std::none_of(state.tracks.begin(), state.tracks.end(), [&](const Track& bus) { return bus.isGroup && bus.id == send.bus; }) ||
            std::any_of(updated.sends.begin(), updated.sends.begin() + slot, [&](const BusSend& other) { return other.bus == send.bus; }))
            return false;
    }
    updated.stereoInput = edited.stereoInput && current.acceptsAudio();
    updated.duplicateInput = edited.duplicateInput && updated.stereoInput && !updated.hasInternalInput();
    if (!current.acceptsAudio())
        updated.inputEffect = InputEffect::none;
    if (current.isGroup)
    {
        updated.inputDevice.clear();
        updated.inputChannel = 0;
        updated.monitor = false;
    }
    updated.printInputEffect &= updated.inputEffect != InputEffect::none;
    if (current.frozen)
    {
        updated.mix.eq = current.mix.eq;
        updated.mix.graphicEq = current.mix.graphicEq;
        updated.mix.compression = current.mix.compression;
        updated.mix.dynamics = current.mix.dynamics;
        updated.dynamicsKey = current.dynamicsKey;
        updated.dynamicsKeyTap = current.dynamicsKeyTap;
        updated.mix.reverb = current.mix.reverb;
        updated.mix.effectsEnabled = current.mix.effectsEnabled;
        updated.plugins = current.plugins;
        updated.guitarRig = current.guitarRig;
        updated.patchMacros = current.patchMacros;
        updated.midiProcessors = current.midiProcessors;
        updated.midiScaleLock = current.midiScaleLock;
    }
    if (!studio::sidechainRoutingValid(state.tracks, state.master, &updated)) return false;
    applyTrackSettings(current, updated, preview);
    return true;
}

void Session::setSynthPreview(const juce::Uuid& id, std::optional<SynthSettings> patch)
{
    const std::scoped_lock guard(mutex);
    if (!patch)
    {
        mixer->clearSynthPreview(id);
        return;
    }
    if (takes.empty() && patch->valid() &&
        std::any_of(state.tracks.begin(), state.tracks.end(), [&](const Track& track) { return track.id == id && track.synth.has_value(); }))
        mixer->setSynthPreview(id, *patch);
}

bool Session::setMasterSettings(const Track& edited, bool preview)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || edited.plugins.size() > PluginRuntime::maxSlots || !edited.mix.dynamics.isValid() ||
        std::any_of(edited.plugins.begin(), edited.plugins.end(), [](const auto& slot) { return !validPluginAutomation(slot.automation); }))
        return false;
    auto updated = state.master;
    updated.mix = edited.mix;
    updated.mix.solo = false;
    updated.plugins = edited.plugins;
    if (!studio::sidechainRoutingValid(state.tracks, updated)) return false;
    applyTrackSettings(state.master, updated, preview);
    return true;
}

bool Session::keepChannelSettingsPreview(int index, const Track& opening, std::span<const PluginHistoryEdit> plugIns)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || (index != -1 && !juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size()))))
        return false;
    auto& current = index == -1 ? state.master : state.tracks[static_cast<size_t>(index)];
    if (current.id != opening.id)
        return false;
    if (!sameChannelSettings(current, opening) || !plugIns.empty())
    {
        checkpoint();
        auto& previous = index == -1 ? past.back()->master : past.back()->tracks[static_cast<size_t>(index)];
        previous = opening;
        if (!plugIns.empty()) rememberPluginHistory(current, plugIns);
    }
    return true;
}

bool Session::keepPluginEditorState(const juce::Uuid& track, const PluginHistoryEdit& edit)
{
    const std::scoped_lock guard(mutex);
    if (!edit.runtime || !edit.openingState) return false;
    if (!takes.empty())
    {
        recordedPluginEdits.emplace_back(track, edit);
        return true;
    }
    return checkpointPluginEdit(track, edit);
}

bool Session::checkpointPluginEdit(const juce::Uuid& track, const PluginHistoryEdit& edit)
{
    const auto found = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const auto& entry) { return entry.id == track; });
    auto* channel = state.master.id == track ? &state.master : found == state.tracks.end() ? nullptr : &*found;
    const auto usesEditedPlugin = [&](const PluginSlot& slot) { return slot.live == edit.runtime; };
    if (channel == nullptr || (!(channel->instrument && usesEditedPlugin(*channel->instrument)) &&
        std::none_of(channel->plugins.begin(), channel->plugins.end(), usesEditedPlugin))) return false;
    // The track may have been renamed, moved, or edited while the plug-in window was open.
    checkpoint();
    rememberPluginHistory(*channel, std::span(&edit, 1));
    return true;
}

void Session::rememberPluginHistory(Track& current, std::span<const PluginHistoryEdit> plugIns)
{
    const auto rememberSlot = [&](PluginSlot& slot, bool freeze) {
        for (const auto& edit : plugIns)
            if (edit.runtime == slot.live && edit.openingState)
            {
                slot.reloadInHistory = true;
                if (freeze)
                {
                    slot.savedState = edit.openingState;
                    slot.vst3Preset.reset();
                    slot.live.reset();
                }
                break;
            }
    };
    const auto rememberTrack = [&](Track& track, bool freeze) {
        if (track.instrument) rememberSlot(*track.instrument, freeze);
        for (auto& slot : track.plugins) rememberSlot(slot, freeze);
    };
    rememberTrack(current, false);
    // All older snapshots referencing this instance saw its original state.
    for (auto& snapshot : past)
    {
        if (snapshot.use_count() > 1) snapshot = std::make_shared<Arrangement>(*snapshot);
        rememberTrack(snapshot->master, true);
        for (auto& track : snapshot->tracks) rememberTrack(track, true);
    }
}

void Session::applyTrackSettings(Track& track, const Track& edited, bool preview)
{
    if (sameChannelSettings(track, edited))
        return;
    if (preview)
        meterRefreshNeeded.store(true, std::memory_order_relaxed);
    else
        checkpoint();
    const auto bypassing = track.mix.effectsEnabled && !edited.mix.effectsEnabled;
    if (&track == &state.master && !track.mix.muted && edited.mix.muted)
        mixer->clearOutput();
    track.name = edited.name;
    track.mix = edited.mix;
    if (track.isMidi && (track.midiInput != edited.midiInput || track.instrument != edited.instrument ||
                        track.synth.has_value() != edited.synth.has_value() || track.drumKit != edited.drumKit ||
                        track.sampleInstrument != edited.sampleInstrument))
    {
        mixer->resetMidi();
        resetPlugins();
    }
    if (track.isMidi && track.midiProcessors != edited.midiProcessors)
    {
        if (recentMidiTrack == track.id) recentMidi.clear();
        if (track.midiProcessors.slots != edited.midiProcessors.slots)
        {
            mixer->resetTrackMidi(static_cast<size_t>(&track - state.tracks.data()), true);
            if (track.instrument && track.instrument->live) track.instrument->live->requestReset();
        }
    }
    track.midiInput = edited.midiInput;
    track.midiInputName = edited.midiInputName;
    if (track.isMidi)
    {
        track.midiProcessors = edited.midiProcessors;
        track.midiScaleLock = edited.midiScaleLock;
    }
    track.instrument = edited.instrument;
    track.synth = edited.synth;
    track.drumKit = edited.drumKit;
    track.sampleInstrument = edited.sampleInstrument;
    track.guitarRig = edited.guitarRig;
    track.patchMacros = edited.patchMacros;
    track.hostMacros = edited.hostMacros;
    track.inputDevice = edited.inputDevice;
    track.internalInputSource = edited.internalInputSource;
    track.inputChannel = edited.inputChannel;
    track.stereoInput = edited.stereoInput;
    track.duplicateInput = edited.duplicateInput;
    track.sends = edited.sends;
    track.dynamicsKey = edited.dynamicsKey;
    track.dynamicsKeyTap = edited.dynamicsKeyTap;
    track.badge = edited.badge;
    track.monitor = edited.monitor;
    track.inputEffect = edited.inputEffect;
    track.printInputEffect = edited.printInputEffect;
    track.recordingOffset = edited.recordingOffset;
    track.plugins = edited.plugins;
    for (const auto& slot : track.plugins)
        if (slot.live)
        {
            slot.live->prepare(rate);
            if (bypassing)
                slot.live->reset();
        }
}

int Session::applyRecordingSetup(Track draft, bool addTrack, uint64_t expectedRevision)
{
    if (!draft.acceptsAudio() || draft.frozen || draft.editLock != EditLock::none || draft.inputDevice.isEmpty() || draft.inputChannel < 0 ||
        draft.inputChannel > (draft.usesInputPair() ? 254 : 255) || draft.plugins.size() > PluginRuntime::maxSlots ||
        std::any_of(draft.cueSends.begin(), draft.cueSends.end(), [](const CueSend& send) { return !send.valid(); }))
        return -1;

    std::unique_lock lock(mutex);
    if (!takes.empty() || state.revision != expectedRevision) return -1;
    const auto found = std::find_if(state.tracks.begin(), state.tracks.end(),
        [&](const Track& track) { return track.id == draft.id; });
    if (!addTrack)
    {
        if (found == state.tracks.end() || !found->acceptsAudio() || found->frozen || found->editLock != EditLock::none) return -1;
        const auto index = static_cast<int>(found - state.tracks.begin());
        if (!sameChannelSettings(*found, draft) || found->cueSends != draft.cueSends)
        {
            checkpoint();
            applyTrackSettings(*found, draft, true);
            found->cueSends = draft.cueSends;
        }
        return index;
    }
    if (found != state.tracks.end() || state.tracks.size() >= 64) return -1;
    const auto workingRate = rate;
    const auto count = state.tracks.size();
    lock.unlock();
    auto ready = std::make_unique<Mixer>(workingRate, count + 1);
    lock.lock();
    if (!takes.empty() || state.revision != expectedRevision || rate != workingRate) return -1;
    checkpoint();
    draft.colourIndex = nextTrackColour(state.tracks);
    state.tracks.push_back(std::move(draft));
    auto retired = std::move(mixer);
    resetMixer(std::move(ready));
    lock.unlock();
    return static_cast<int>(count);
}

juce::String Session::readSampleInstrument(const juce::File& file, int64_t available, SampleInstrument& result)
{
    auto source = std::make_shared<AudioSource>();
    if (const auto error = readAudio(file, available, *source); error.isNotEmpty())
        return error;
    source->name = file.getFileNameWithoutExtension().substring(0, 200);
    source->externalFile = file;
    const auto duration = source->duration();
    result = {std::move(source), 0, duration, 60, 0};
    return {};
}

bool Session::setSampleInstrument(const juce::Uuid& id, SampleInstrument sample, uint64_t revision)
{
    const std::scoped_lock lock(mutex);
    const auto found = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == id; });
    if (!takes.empty() || state.revision != revision || found == state.tracks.end() ||
        !found->isMidi || found->frozen || found->editLock != EditLock::none)
        return false;
    std::vector<Clip> assets;
    if (!prepareSamplerAudio(sample, assets)) return false;
    if (sample.keyboard && found->sampleInstrument && found->sampleInstrument->keyboard &&
        *sample.keyboard == *found->sampleInstrument->keyboard)
        sample.keyboard = found->sampleInstrument->keyboard;
    if (sample.padBank && found->sampleInstrument && found->sampleInstrument->padBank &&
        *sample.padBank == *found->sampleInstrument->padBank)
        sample.padBank = found->sampleInstrument->padBank;
    auto next = *found;
    next.instrument.reset();
    next.synth.reset();
    next.drumKit = false;
    next.sampleInstrument = std::move(sample);
    next.badge = TrackBadge::sample;
    applyTrackSettings(*found, next);
    return true;
}

bool Session::setGuitarRig(const juce::Uuid& id, std::optional<GuitarRig> rig, uint64_t revision)
{
    const std::scoped_lock lock(mutex);
    const auto found = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == id; });
    if (!takes.empty() || state.revision != revision || found == state.tracks.end() || found->isGroup || found->frozen ||
        (!found->acceptsAudio() && !found->guitarRig) ||
        (rig && !rig->valid()))
        return false;
    if (found->guitarRig != rig)
    {
        checkpoint();
        found->guitarRig = std::move(rig);
    }
    return true;
}

bool Session::setPatchMacros(const juce::Uuid& id, const PatchMacros& macros, uint64_t revision, bool undoable)
{
    const std::scoped_lock lock(mutex);
    const auto found = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == id; });
    if (state.revision != revision || found == state.tracks.end() || found->frozen || !macros.valid())
        return false;
    if (found->patchMacros != macros)
    {
        checkpoint(undoable);
        found->patchMacros = macros;
    }
    return true;
}

bool Session::applyTrackPatch(const juce::Uuid& id, const Track& patch, uint64_t revision,
                              TrackPatchScope scope, bool preview, const Track* opening)
{
    const std::scoped_lock lock(mutex);
    const auto found = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& item) { return item.id == id; });
    const auto full = scope == TrackPatchScope::full;
    if (!takes.empty() || state.revision != revision || found == state.tracks.end() || found->frozen ||
        found->isGroup || patch.isGroup || (full && (found->isMidi != patch.isMidi ||
        (patch.sampleInstrument && !patch.sampleInstrument->valid()))))
        return false;
    auto next = *found;
    next.mix = patch.mix;
    next.mix.muted = found->mix.muted;
    next.mix.solo = found->mix.solo;
    next.plugins = patch.plugins;
    if (full || opening)
    {
        const auto& voice = full ? patch : *opening;
        next.instrument = voice.instrument;
        next.synth = voice.synth;
        next.drumKit = voice.drumKit;
        next.sampleInstrument = voice.sampleInstrument;
        if (full && next.sampleInstrument)
        {
            std::vector<Clip> assets;
            if (!prepareSamplerAudio(*next.sampleInstrument, assets)) return false;
        }
        next.badge = voice.badge;
    }
    next.guitarRig = patch.guitarRig;
    next.patchMacros = patch.patchMacros;
    next.hostMacros = opening ? opening->hostMacros : found->hostMacros;
    if (patch.hostMacros)
    {
        auto portable = patch;
        if (!full) portable.instrument.reset();
        studio::limitHostMacrosToPatch(portable);
        next.hostMacros = std::move(portable.hostMacros);
    }
    const auto assignSlot = [&](PluginSlot& slot) {
        const auto used = [&](const Track& channel) {
            return (channel.instrument && channel.instrument->id == slot.id) ||
                std::any_of(channel.plugins.begin(), channel.plugins.end(), [&](const PluginSlot& other) {
                    return other.id == slot.id;
                });
        };
        if (used(state.master) || std::any_of(state.tracks.begin(), state.tracks.end(), [&](const Track& track) {
                return &track != &*found && used(track);
            })) slot.id = juce::Uuid{};
    };
    for (auto& slot : next.plugins) assignSlot(slot);
    if (full && next.instrument) assignSlot(*next.instrument);
    if (patch.hostMacros) studio::remapLocalHostMacros(next, patch);
    applyTrackSettings(*found, next, preview);
    return true;
}

void Session::setTrackMix(int index, const MixSettings& mix, bool undoable)
{
    const std::scoped_lock guard(mutex);
    if (takes.empty() && juce::isPositiveAndBelow(index, static_cast<int>(state.tracks.size())))
        changeMix(state.tracks[static_cast<size_t>(index)], mix, undoable);
}

void Session::setMasterMix(const MixSettings& mix, bool undoable)
{
    const std::scoped_lock guard(mutex);
    if (takes.empty())
        changeMix(state.master, mix, undoable);
}

std::optional<MixSettings> Session::adjustFader(int index, MixSettings::Fader field, float value, bool undoable)
{
    // A drag changes a single field. Do not copy the arrangement or write back
    // stale values for the other controls from a previous UI refresh.
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !std::isfinite(value) || index < -1 || index >= static_cast<int>(state.tracks.size()))
        return {};
    auto& track = index < 0 ? state.master : state.tracks[static_cast<size_t>(index)];
    auto mix = track.mix;
    MixSettings::setMixValue(mix, field, value);
    changeMix(track, mix, undoable);
    return track.mix;
}

void Session::changeMix(Track& track, const MixSettings& requested, bool undoable)
{
    if (!requested.dynamics.isValid())
        return;
    auto mix = requested;
    if (track.frozen)
    {
        mix.eq = track.mix.eq;
        mix.graphicEq = track.mix.graphicEq;
        mix.compression = track.mix.compression;
        mix.dynamics = track.mix.dynamics;
        mix.reverb = track.mix.reverb;
        mix.effectsEnabled = track.mix.effectsEnabled;
    }
    if (track.mix == mix)
        return;
    checkpoint(undoable);
    const auto bypassing = track.mix.effectsEnabled && !mix.effectsEnabled;
    if (&track == &state.master && !track.mix.muted && mix.muted)
        mixer->clearOutput();
    track.mix = mix;
    if (bypassing)
        for (const auto& slot : track.plugins)
            if (slot.live)
                slot.live->reset();
}

void Session::setMaster(float value, bool undoable)
{
    const std::scoped_lock guard(mutex);
    if (takes.empty())
    {
        auto mix = state.master.mix;
        mix.gain = value;
        changeMix(state.master, mix, undoable);
    }
}

void Session::setMasterBalance(float value, bool undoable)
{
    const std::scoped_lock guard(mutex);
    if (takes.empty())
    {
        auto mix = state.master.mix;
        mix.pan = juce::jlimit(-1.0f, 1.0f, value);
        changeMix(state.master, mix, undoable);
    }
}

void Session::setMasterMute(bool muted)
{
    const std::scoped_lock guard(mutex);
    auto mix = state.master.mix;
    mix.muted = muted;
    changeMix(state.master, mix, true);
}
