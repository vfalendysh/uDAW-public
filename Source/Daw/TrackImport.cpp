#include "TrackImportRemap.h"
#include "InternalRecording.h"
#include "ClipLauncher.h"
#include "PluginHost.h"
#include "SidechainRouting.h"

namespace studio
{
namespace
{
juce::Uuid copied(const std::map<juce::Uuid, juce::Uuid>& map, const juce::Uuid& id)
{
    const auto found = map.find(id);
    return found == map.end() ? juce::Uuid::null() : found->second;
}

void remapAudio(Clip& clip, TrackImportIds& ids)
{
    if (!clip.clipGroup.isNull()) clip.clipGroup = ids.clipGroups.try_emplace(clip.clipGroup, juce::Uuid{}).first->second;
    if (clip.compSource)
        if (const auto source = copied(ids.audio, clip.compSource->id); !source.isNull()) clip.compSource->id = source;
        else clip.compSource.reset();
    clip.launcherSource = copied(ids.launcher, clip.launcherSource);
    if (clip.compound)
    {
        auto content = std::make_shared<CompoundAudioClip>(*clip.compound);
        for (auto& event : content->events) remapAudio(event, ids);
        clip.compound = std::move(content);
    }
    if (clip.offlineFx)
    {
        auto take = std::make_shared<OfflineFxTake>(*clip.offlineFx);
        remapAudio(take->dry, ids);
        clip.offlineFx = std::move(take);
    }
}

void remapMidi(MidiClip& clip, const juce::Uuid& track, TrackImportIds& ids)
{
    clip.track = track;
    clip.id = ids.midi.try_emplace(clip.id, juce::Uuid{}).first->second;
    if (clip.compSource)
        if (const auto origin = copied(ids.midi, clip.compSource->id); !origin.isNull()) clip.compSource->id = origin;
        else clip.compSource.reset();
    clip.launcherSource = copied(ids.launcher, clip.launcherSource);
    if (!clip.clipGroup.isNull()) clip.clipGroup = ids.clipGroups.try_emplace(clip.clipGroup, juce::Uuid{}).first->second;
    if (!clip.patternLink.isNull()) clip.patternLink = ids.patternLinks.try_emplace(clip.patternLink, juce::Uuid{}).first->second;
    if (clip.drummer) clip.drummer->rhythm = ids.importedTrack(clip.drummer->rhythm);
    if (clip.band)
    {
        clip.band->harmony = ids.importedTrack(clip.band->harmony);
        clip.band->rhythm = ids.importedTrack(clip.band->rhythm);
    }
}
}

juce::String prepareTrackImport(TrackImportResult& result, const TrackImportCatalog& catalog, const Arrangement& destination,
                               const TrackImportPlan& plan, double rate) try
{
    result = {};
    if (plan.tracks.empty()) return "Select at least one track to import.";
    if (destination.tracks.size() + plan.tracks.size() > 64) return "This import exceeds the project's 64-track limit.";
    PreparedProject prepared;
    TrackImportIds ids;
    if (const auto error = Session::loadTrackImport(catalog, plan, prepared, ids.audio); error.isNotEmpty()) return error;
    const auto& source = prepared.arrangement;
    auto imported = Session::copyTracks(source, plan.tracks);
    if (imported.tracks.size() != plan.tracks.size()) return "The source track selection changed.";
    if (destination.midiClips.size() + imported.midiClips.size() > 4096) return "This import exceeds the project's MIDI clip limit.";

    result.arrangement = destination;
    result.revision = destination.revision;
    result.rate = rate;
    result.warnings = plan.warnings;
    for (const auto& row : imported.tracks)
    {
        const auto id = ids.tracks.try_emplace(row.id).first->second;
        result.inserted.push_back(id);
        for (const auto& slot : row.plugins) ids.slots.try_emplace({row.id, slot.id});
        if (row.instrument) ids.slots.try_emplace({row.id, row.instrument->id});
        if (!row.editGroup.isNull()) ids.editGroups.try_emplace(row.editGroup);
    }
    for (const auto& clip : imported.midiClips) ids.midi.try_emplace(clip.id);
    for (const auto& [owner, variants] : imported.trackAlternatives)
        for (const auto& item : variants.stored)
            for (const auto& midi : item.content->midi) ids.midi.try_emplace(midi.id);
    importTrackLauncher(source, result, ids, plan.launcher);
    const auto route = [&](const juce::Uuid& id) {
        if (const auto local = ids.importedTrack(id); !local.isNull()) return local;
        return copied(plan.mapped, id);
    };
    for (auto& track : imported.tracks)
    {
        const auto id = track.id;
        track.id = ids.importedTrack(id);
        track.outputGroup = route(track.outputGroup);
        for (auto& send : track.sends)
        {
            send.bus = route(send.bus);
            if (send.bus.isNull()) send = {};
        }
        for (size_t index = 0; index < track.sends.size(); ++index)
            if (!track.sends[index].bus.isNull() && std::any_of(track.sends.begin(), track.sends.begin() + index,
                [&](const BusSend& send) { return send.bus == track.sends[index].bus; }))
                return track.name + " has two sends mapped to the same bus. Map one to a different bus or skip it.";
        track.dynamicsKey = route(track.dynamicsKey);
        if (track.hasInternalInput())
        {
            track.internalInputSource = route(track.internalInputSource);
            if (!track.hasInternalInput())
            {
                // A skipped route must not select a physical input or bind to an unrelated channel.
                track.internalInputSource = juce::Uuid{};
                result.warnings.add(track.name + " / Internal recording source skipped. Choose a source before recording.");
            }
        }
        const auto fixSlot = [&](PluginSlot& slot) {
            slot.sidechainSource = route(slot.sidechainSource);
            slot.id = ids.slots.at({id, slot.id});
        };
        for (auto& slot : track.plugins) fixSlot(slot);
        if (track.instrument) fixSlot(*track.instrument);
        track.editGroup = copied(ids.editGroups, track.editGroup);
        track.mix.solo = false;
        if (track.inputDevice.isNotEmpty() || track.midiInput.isNotEmpty() || track.monitor || track.cueSends != CueSends{})
            result.warnings.add(track.name + " / Source hardware, monitoring and cue assignments skipped.");
        track.inputDevice.clear();
        track.inputChannel = 0;
        track.midiInput.clear();
        track.midiInputName.clear();
        track.monitor = track.duplicateInput = false;
        if (!track.hasInternalInput()) track.stereoInput = false;
        track.cueSends = {};
        if (!plan.sharedReturns) track.mix.sharedReverbSend = track.mix.sharedDelaySend = 0;
        if (track.hostMacros)
            for (auto& macro : track.hostMacros->controls)
            {
                if (macro.midi) result.warnings.addIfNotAlreadyThere(track.name + " / Host Macro MIDI Learn bindings skipped.");
                macro.midi.reset();
                std::erase_if(macro.assignments, [&](auto& assignment) {
                    if (const auto mapped = ids.target(source, assignment.target)) { assignment.target = *mapped; return false; }
                    result.warnings.addIfNotAlreadyThere(track.name + " / Macro target skipped: " + assignment.name);
                    return true;
                });
            }
        PluginRuntime::loadProjectInserts(track, rate);
        if (track.instrument && !track.instrument->live)
        {
            juce::String error;
            track.instrument->live = PluginRuntime::load(*track.instrument, rate, false, error, true, false);
        }
        const auto reportMissing = [&](const PluginSlot& slot) {
            if (!slot.live) result.warnings.add(track.name + " / Device unavailable: " + slot.name);
        };
        for (const auto& slot : track.plugins) reportMissing(slot);
        if (track.instrument) reportMissing(*track.instrument);
        result.arrangement.tracks.push_back(std::move(track));
    }
    if (!sidechainRoutingValid(result.arrangement.tracks, result.arrangement.master))
        return "These mappings would create a feedback loop. Choose another destination or skip the reference.";

    for (size_t row = destination.tracks.size(); row < result.arrangement.tracks.size(); ++row)
    {
        const auto& track = result.arrangement.tracks[row];
        if (track.hasInternalInput() && internalInputTrack(result.arrangement.tracks, track.internalInputSource) >= 0)
            if (const auto* reason = internalInputProblem(result.arrangement.tracks, track))
                return track.name + " / " + reason;
    }
    const auto originalCount = static_cast<int>(destination.tracks.size());
    const auto lastQuarter = destination.timing().quarterAtTime(Session::maxTime);
    for (auto& clip : imported.clips)
    {
        clip.track += originalCount;
        remapAudio(clip, ids);
        result.arrangement.clips.push_back(std::move(clip));
    }
    for (auto& clip : imported.midiClips)
    {
        if (clip.end() > lastQuarter) return "Imported MIDI would extend past the destination timeline.";
        remapMidi(clip, ids.importedTrack(clip.track), ids);
        result.arrangement.midiClips.push_back(std::move(clip));
    }
    for (auto& [id, variants] : imported.trackAlternatives)
    {
        const auto track = ids.importedTrack(id);
        for (auto& item : variants.stored)
        {
            auto content = std::make_shared<AlternativeContent>(*item.content);
            for (auto& clip : content->audio) remapAudio(clip, ids);
            for (auto& clip : content->midi)
            {
                if (clip.end() > lastQuarter) return "Imported MIDI alternatives would extend past the destination timeline.";
                remapMidi(clip, track, ids);
            }
            item.compGroup = copied(ids.editGroups, item.compGroup);
            item.content = std::move(content);
        }
        result.arrangement.trackAlternatives.emplace(track, std::move(variants));
    }
    importTrackVcas(source, result, ids, plan.vca);
    importTrackModulation(source, result, ids);
    return {};
}
catch (const std::exception&) { return "Could not prepare the selected track import."; }
}
