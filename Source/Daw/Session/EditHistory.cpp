#include "../Session.h"
#include "../Mixer.h"
#include "../PluginHost.h"
#include "SessionDetail.h"

#include <set>

using SessionDetail::sameChannelSettings;

void Session::checkpoint(bool undoable)
{
    if (undoable)
    {
        if (past.size() == historyLimit)
            past.erase(past.begin());
        past.push_back(std::make_shared<Arrangement>(state));
    }
    future.clear();
    state.revision = ++nextRevision;
    meterRefreshNeeded.store(true, std::memory_order_relaxed);
}

bool Session::restore(std::unique_lock<std::mutex>& guard, HistoryStack& from, HistoryStack& to, size_t steps)
{
    if (!takes.empty() || steps == 0 || steps > from.size())
        return false;
    const auto revision = state.revision;
    const auto workingRate = rate;
    const auto skip = skipSavedPlugins;
    const auto target = from[from.size() - steps];
    const auto tracks = state.tracks;
    const auto master = state.master;
    guard.unlock();
    auto restored = *target;
    std::set<PluginRuntime*> assigned;
    const auto reserve = [&assigned](const Track& track) {
        if (track.instrument && track.instrument->live) assigned.insert(track.instrument->live.get());
        for (const auto& slot : track.plugins)
            if (slot.live) assigned.insert(slot.live.get());
    };
    reserve(restored.master);
    for (const auto& track : restored.tracks) reserve(track);
    auto dormant = assigned;
    const auto excludeActive = [&](const Track& track) {
        if (track.instrument) dormant.erase(track.instrument->live.get());
        for (const auto& slot : track.plugins) dormant.erase(slot.live.get());
    };
    excludeActive(master);
    for (const auto& track : tracks) excludeActive(track);
    const auto prepareSlot = [&](PluginSlot& slot, const PluginSlot* active, bool instrument) {
        if (skip || slot.live) return;
        if (!instrument && !slot.reloadInHistory && !PluginRuntime::autoLoadsInsert(slot, true)) return;
        if (active && active->live && !assigned.contains(active->live.get()) && slot.savedState && !slot.savedState->isEmpty() &&
            slot.sidechainSource == active->sidechainSource)
        {
            const auto xml = juce::parseXML(slot.description);
            juce::PluginDescription description;
            if ((slot.description == active->description || (xml && description.loadFromXml(*xml) &&
                 PluginRuntime::sameExternalClass(description, active->live->description()))) &&
                active->live->captureState() == *slot.savedState)
            {
                slot.live = active->live;
                assigned.insert(slot.live.get());
            }
        }
        if (slot.reloadInHistory && !slot.live)
        {
            juce::String error;
            slot.live = PluginRuntime::load(slot, workingRate, false, error, instrument, false);
        }
    };
    const auto prepareTrack = [&](Track& track, const Track* active) {
        if (track.instrument)
            prepareSlot(*track.instrument, active && active->instrument ? &*active->instrument : nullptr, true);
        const auto findSlot = [](const Track& owner, const juce::Uuid& id) -> const PluginSlot* {
            const auto slot = std::find_if(owner.plugins.begin(), owner.plugins.end(), [&](const PluginSlot& item) { return item.id == id; });
            return slot == owner.plugins.end() ? nullptr : &*slot;
        };
        for (auto& slot : track.plugins)
        {
            auto* live = active ? findSlot(*active, slot.id) : nullptr;
            if (!live) live = findSlot(master, slot.id);
            if (!live)
                for (const auto& owner : tracks)
                    if ((live = findSlot(owner, slot.id))) break;
            prepareSlot(slot, live, false);
        }
        if (!skip) PluginRuntime::loadStockInserts(track, workingRate, true);
    };
    for (auto& track : restored.tracks)
    {
        const auto active = std::find_if(tracks.begin(), tracks.end(), [&](const auto& prior) { return track.id == prior.id; });
        prepareTrack(track, active != tracks.end() ? &*active : nullptr);
    }
    prepareTrack(restored.master, &master);
    if (!skip) loadSavedMidiInstruments(restored, workingRate);
    auto readyMixer = std::make_unique<Mixer>(workingRate, restored.tracks.size());
    guard.lock();
    if (!takes.empty() || state.revision != revision || rate != workingRate || skipSavedPlugins != skip || steps > from.size())
        return false;
    // Instances retained only by history may have missed a working-rate change.
    for (auto* runtime : dormant) runtime->prepare(workingRate);
    to.reserve(to.size() + steps);
    to.push_back(std::make_shared<Arrangement>(std::move(state)));
    for (size_t step = 1; step < steps; ++step)
    {
        to.push_back(std::move(from.back()));
        from.pop_back();
    }
    from.pop_back();
    state = std::move(restored);
    state.revision = ++nextRevision;
    auditionTrack = -1;
    auto retired = std::move(mixer);
    resetMixer(std::move(readyMixer));
    guard.unlock();
    return true;
}

bool Session::removeTrackFolder(const juce::Uuid& id, const std::vector<TrackFolder>& current)
{
    auto updated = current;
    if (std::erase_if(updated, [&](const auto& folder) { return folder.id == id; }) == 0) return false;
    const std::scoped_lock guard(mutex);
    if (!takes.empty()) return false;
    state.folderHistory = current;
    checkpoint();
    state.folderHistory = std::move(updated);
    return true;
}

void Session::syncTrackFolders(const std::vector<TrackFolder>& current)
{
    const std::scoped_lock guard(mutex);
    if (state.folderHistory && *state.folderHistory != current) state.folderHistory = current;
}

bool Session::undo() { std::unique_lock guard(mutex); return restore(guard, past, future); }
bool Session::redo() { std::unique_lock guard(mutex); return restore(guard, future, past); }
bool Session::canUndo() const { const std::scoped_lock guard(mutex); return !past.empty(); }
bool Session::canRedo() const { const std::scoped_lock guard(mutex); return !future.empty(); }

namespace
{
using EditEntry = Session::EditHistory::Entry;

juce::String historyNumber(double before, double after, const juce::String& suffix)
{
    return juce::String(before, 1) + suffix + " → " + juce::String(after, 1) + suffix;
}

void describeChannelChange(const Track& before, const Track& after, EditEntry& entry)
{
    const auto add = [&entry](bool changed, const char* name, juce::String value = {}) {
        if (changed) entry.fields.push_back({name, std::move(value)});
    };
    const auto& old = before.mix;
    const auto& now = after.mix;
    if (old.gain != now.gain)
        add(true, "Gain", juce::Decibels::toString(juce::Decibels::gainToDecibels(old.gain), 1) +
            " → " + juce::Decibels::toString(juce::Decibels::gainToDecibels(now.gain), 1));
    if (old.pan != now.pan)
        add(true, "Pan / Balance", historyNumber(old.pan * 100, now.pan * 100, "%"));
    add(old.muted != now.muted, now.muted ? "Muted" : "Unmuted");
    add(old.solo != now.solo, "Solo");
    add(old.effectsEnabled != now.effectsEnabled, "FX");
    add(old.eq != now.eq, "Tone");
    add(old.graphicEq != now.graphicEq, "Equalizer");
    add(old.compression != now.compression || old.dynamics != now.dynamics, "Dynamics");
    add(old.reverb != now.reverb, "Reverb");
    add(old.sharedReverbSend != now.sharedReverbSend, "Reverb send");
    add(old.sharedDelaySend != now.sharedDelaySend, "Delay send");
    add(old.sharedReverbReturn != now.sharedReverbReturn, "Reverb return");
    add(old.sharedDelayReturn != now.sharedDelayReturn, "Delay return");
    add(before.plugins != after.plugins, "Inserts");
    add(before.monitor != after.monitor, "Monitor");
    add(before.inputDevice != after.inputDevice || before.inputChannel != after.inputChannel ||
        before.stereoInput != after.stereoInput || before.duplicateInput != after.duplicateInput || before.midiInput != after.midiInput,
        "Recording input");
    add(before.recordingOffset != after.recordingOffset, "Recording offset");
    add(before.inputEffect != after.inputEffect || before.printInputEffect != after.printInputEffect, "Input FX");
    add(before.outputGroup != after.outputGroup, "Output routing");
    add(before.sends != after.sends, "Bus sends");
    add(before.dynamicsKey != after.dynamicsKey, "Sidechain source");
    add(before.colourIndex != after.colourIndex || before.colourPreset != after.colourPreset, "Track color");
    add(before.badge != after.badge, "Track icon");
    add(before.frozen != after.frozen, after.frozen ? "Frozen" : "Unfrozen");
    add(before.editGroup != after.editGroup, "Linked editing");
    add(before.followSectionTranspose != after.followSectionTranspose, "Follow section transposition");
    add(before.instrument != after.instrument || before.synth != after.synth ||
        before.sampleInstrument != after.sampleInstrument, "Instrument");
    add(before.guitarRig != after.guitarRig, "Guitar and bass rig");
    add(before.patchMacros != after.patchMacros, "Patch macros");
    add(before.hostMacros != after.hostMacros, "Host macros");
    add(before.drumKit != after.drumKit || before.drummerStyle != after.drummerStyle || before.drummerFollow != after.drummerFollow,
        "Drummer");
}

EditEntry describeHistoryEdit(const Arrangement& before, const Arrangement& after)
{
    const auto [oldTrack, newTrack] = std::mismatch(before.tracks.begin(), before.tracks.end(), after.tracks.begin(), after.tracks.end(),
        [](const Track& old, const Track& now) { return old.id == now.id; });
    if (oldTrack != before.tracks.end() || newTrack != after.tracks.end())
    {
        const auto namedTracks = [](const Arrangement& source, const Arrangement& other) {
            juce::StringArray names;
            for (const auto& track : source.tracks)
                if (std::none_of(other.tracks.begin(), other.tracks.end(), [&](const Track& item) { return item.id == track.id; }))
                    names.add(track.name);
            return names;
        };
        const auto added = namedTracks(after, before), removed = namedTracks(before, after);
        if (!added.isEmpty() && !removed.isEmpty())
            return {"Replaced tracks", removed.joinIntoString(", ") + " → " + added.joinIntoString(", ")};
        if (!added.isEmpty()) return {added.size() == 1 ? "Added track" : "Added tracks", added.joinIntoString(", ")};
        if (!removed.isEmpty()) return {removed.size() == 1 ? "Removed track" : "Removed tracks", removed.joinIntoString(", ")};
        return {"Changed track order", oldTrack->name + " / " + newTrack->name};
    }
    if (before.clips != after.clips)
    {
        const auto [old, now] = std::mismatch(before.clips.begin(), before.clips.end(), after.clips.begin(), after.clips.end());
        if (before.clips.size() != after.clips.size())
        {
            const auto addedClip = after.clips.size() > before.clips.size();
            return {addedClip ? "Added audio clips" : "Removed audio clips", (addedClip ? now : old)->displayName()};
        }
        EditEntry entry {"Edited audio clips", now->displayName()};
        const auto add = [&](bool changed, const char* field) { if (changed) entry.fields.push_back({field, {}}); };
        add(old->source != now->source, "Audio source");
        add(old->name != now->name, "Clip name");
        add(old->start != now->start || old->track != now->track || old->lane != now->lane, "Clip position");
        add(old->in != now->in || old->out != now->out, "Clip trim");
        add(old->gain != now->gain, "Gain");
        add(old->muted != now->muted, now->muted ? "Muted" : "Unmuted");
        add(old->fadeIn != now->fadeIn || old->fadeInOffset != now->fadeInOffset || old->fadeInShape != now->fadeInShape, "Fade in");
        add(old->fadeOut != now->fadeOut || old->fadeOutOffset != now->fadeOutOffset || old->fadeOutShape != now->fadeOutShape, "Fade out");
        add(old->invertedPolarity != now->invertedPolarity, "Polarity");
        return entry;
    }
    if (before.midiClips != after.midiClips)
    {
        const auto [old, now] = std::mismatch(before.midiClips.begin(), before.midiClips.end(), after.midiClips.begin(), after.midiClips.end());
        return {"Edited MIDI patterns", now != after.midiClips.end() ? now->name : old->name};
    }
    if (after.tempoChanges != before.tempoChanges &&
        (std::any_of(after.tempoChanges.begin(), after.tempoChanges.end(), [](const auto& change) { return change.overrides != SectionOverrides{}; }) ||
         std::any_of(before.tempoChanges.begin(), before.tempoChanges.end(), [](const auto& change) { return change.overrides != SectionOverrides{}; })))
        return {"Edited overrides"};
    if (after.bpm != before.bpm)
        return {"Edited tempo or meter", {}, {{"Tempo", historyNumber(before.bpm, after.bpm, " BPM")}}};
    if (after.signature != before.signature || after.tempoChanges != before.tempoChanges)
        return {"Edited tempo or meter"};
    if (after.hostModulation != before.hostModulation) return {"Edited host modulation"};
    if (after.markers != before.markers) return {"Edited markers"};
    if (after.chords != before.chords) return {"Edited chords"};
    if (after.range != before.range) return {"Changed project range"};
    for (size_t i = 0; i < after.tracks.size(); ++i)
    {
        const auto& old = before.tracks[i];
        const auto& now = after.tracks[i];
        if (old.name != now.name) return {"Renamed track", old.name + " → " + now.name};
        if (old.automation != now.automation || old.automationVisibility != now.automationVisibility ||
            old.automationLanes != now.automationLanes || old.hiddenAutomationLanes != now.hiddenAutomationLanes)
        {
            const auto previousLanes = old.existingAutomationLanes();
            const auto currentLanes = now.existingAutomationLanes();
            EditEntry entry {(currentLanes & ~previousLanes) != 0 ? "Added automation lane" :
                (previousLanes & ~currentLanes) != 0 ? "Deleted automation lane" :
                old.automation != now.automation ? "Edited automation" :
                old.automationVisibility != now.automationVisibility ? "Changed automation visibility" : "Changed automation settings", now.name};
            for (size_t lane = 0; lane < automationLaneCount; ++lane)
                if (old.automation[lane] != now.automation[lane] || old.automationLanes[lane] != now.automationLanes[lane] ||
                    (((old.automationVisibility.value_or(0) ^ now.automationVisibility.value_or(0)) |
                      (previousLanes ^ currentLanes)) & (1u << lane)) != 0)
                {
                    const auto parameter = static_cast<AutomationParameter>(lane);
                    const auto stage = automationStage(parameter);
                    const auto field = automationParameter(AutomationStage::mixer, parameter);
                    entry.fields.push_back({automationParameterNames[static_cast<size_t>(field)],
                        automationStageNames[static_cast<size_t>(stage)]});
                }
            return entry;
        }
    }
    EditEntry entry {"Changed track settings"};
    juce::StringArray targets;
    for (size_t i = 0; i < after.tracks.size(); ++i)
    {
        const auto& old = before.tracks[i];
        const auto& now = after.tracks[i];
        if (sameChannelSettings(old, now) && old.outputGroup == now.outputGroup && old.editGroup == now.editGroup &&
            old.colourIndex == now.colourIndex && old.colourPreset == now.colourPreset && old.frozen == now.frozen &&
            old.followSectionTranspose == now.followSectionTranspose && old.drummerStyle == now.drummerStyle && old.drummerFollow == now.drummerFollow)
            continue;
        const auto size = entry.fields.size();
        describeChannelChange(old, now, entry);
        if (entry.fields.size() != size) targets.add(now.name);
    }
    if (entry.fields.empty())
    {
        entry.label = "Changed master settings";
        describeChannelChange(before.master, after.master, entry);
    }
    if (entry.fields.empty() && before.master.automation != after.master.automation)
        return {"Edited automation", {}, {{"Master", {}}}};
    if (entry.fields.empty()) entry.label = "No visible changes";
    entry.target = targets.joinIntoString(", ");
    return entry;
}
}

std::optional<Session::EditHistory> Session::editHistorySince(uint64_t revision, uint64_t previousSettings) const
{
    const std::scoped_lock guard(mutex);
    if (revision == state.revision && previousSettings == settingsRevision)
        return std::nullopt;

    EditHistory history {{}, static_cast<int>(past.size()), state.revision, settingsRevision};
    const Arrangement* previous = nullptr;
    const auto add = [&](const Arrangement& next) {
        history.entries.push_back(previous ? describeHistoryEdit(*previous, next) : EditEntry{});
        previous = &next;
    };
    for (const auto& snapshot : past) add(*snapshot);
    add(state);
    for (auto i = future.rbegin(); i != future.rend(); ++i) add(**i);
    return history;
}

bool Session::jumpToEdit(int target, uint64_t revision, uint64_t previousSettings)
{
    std::unique_lock guard(mutex);
    const auto current = static_cast<int>(past.size());
    if (revision != state.revision || previousSettings != settingsRevision || target < 0 || target == current)
        return false;
    return target < current ? restore(guard, past, future, static_cast<size_t>(current - target))
                            : restore(guard, future, past, static_cast<size_t>(target - current));
}
