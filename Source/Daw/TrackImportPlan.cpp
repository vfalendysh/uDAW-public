#include "TrackImport.h"
#include "AutomationTargets.h"
#include "HostModulation.h"

namespace studio
{
namespace
{
const Track* trackById(const Arrangement& project, const juce::Uuid& id)
{
    const auto found = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& row) { return row.id == id; });
    return found == project.tracks.end() ? nullptr : &*found;
}

enum class Use { bus, key, midi, modulation, recording };
}

bool trackImportCompatible(const TrackImportDependency& dependency, const Track& track)
{
    return dependency.canMap && (!dependency.needsBus || track.isGroup) &&
        (!dependency.needsAudioKey || track.isGroup || track.acceptsAudio());
}

TrackImportPlan planTrackImport(const Arrangement& source, const Arrangement& destination, const TrackImportOptions& options)
{
    TrackImportPlan plan;
    plan.sharedReturns = options.sharedReturns;
    plan.launcher = options.launcher;
    plan.vca = options.vca;
    std::set<juce::Uuid> included;
    for (const auto& row : source.tracks)
        if (std::find(options.selected.begin(), options.selected.end(), row.id) != options.selected.end()) included.insert(row.id);
    const auto direct = included;
    std::map<juce::Uuid, TrackImportDependency> choices;
    const auto add = [&](const juce::Uuid& id, Use use, const juce::String& explanation) {
        if (id.isNull() || id == source.master.id || direct.contains(id)) return;
        auto& reference = choices[id];
        reference.id = id;
        const auto* channel = trackById(source, id);
        reference.missing = !channel;
        reference.name = channel ? channel->name : "Unavailable track " + id.toString().substring(0, 8);
        reference.uses.addIfNotAlreadyThere(explanation);
        reference.needsBus |= use == Use::bus;
        reference.needsAudioKey |= use == Use::key;
        reference.canMap |= use == Use::bus || use == Use::key || use == Use::recording;
        const auto found = options.choices.find(id);
        reference.choice = found != options.choices.end() ? found->second : TrackImportChoice{
            options.includeDependencies && channel ? ImportReference::include : ImportReference::skip};
        if (reference.choice.action == ImportReference::include && channel) included.insert(id);
    };
    const auto targets = [&](const Track& track) {
        if (track.hostMacros)
            for (const auto& macro : track.hostMacros->controls)
                for (const auto& mapping : macro.assignments)
                {
                    auto owner = mapping.target.channel;
                    if (mapping.target.kind == AutomationTargetKind::device)
                    {
                        const auto resolved = locatePluginAutomation(source, {owner, -1, {}, mapping.target.slot});
                        if (resolved.track >= 0) owner = source.tracks[static_cast<size_t>(resolved.track)].id;
                    }
                    add(owner, Use::modulation, track.name + " / Host Macro target");
                }
    };
    std::set<juce::Uuid> walked;
    while (walked.size() != included.size())
        for (const auto& track : source.tracks)
        {
            if (!included.contains(track.id) || !walked.insert(track.id).second) continue;
            add(track.outputGroup, Use::bus, track.name + " / Output bus");
            add(track.internalInputSource, Use::recording, track.name + " / Internal recording source");
            for (const auto& send : track.sends)
                if (send.gain > 0) add(send.bus, Use::bus, track.name + " / Bus send");
            add(track.dynamicsKey, Use::key, track.name + " / Dynamics sidechain");
            for (const auto& slot : track.plugins) add(slot.sidechainSource, Use::key, track.name + " / " + slot.name + " sidechain");
            for (const auto& clip : source.midiClips)
                if (clip.track == track.id)
                {
                    if (clip.drummer) add(clip.drummer->rhythm, Use::midi, track.name + " / Drummer reference");
                    if (clip.band)
                    {
                        add(clip.band->harmony, Use::midi, track.name + " / Harmony reference");
                        add(clip.band->rhythm, Use::midi, track.name + " / Rhythm reference");
                    }
                }
            targets(track);
        }
    for (auto& [id, row] : choices)
    {
        if (!included.contains(id) && row.choice.action == ImportReference::map)
        {
            if (const auto* target = trackById(destination, row.choice.mapped); target && trackImportCompatible(row, *target))
                plan.mapped.emplace(id, target->id);
            else row.choice = {};
        }
        if (!included.contains(id) && !plan.mapped.contains(id))
            plan.warnings.add(row.name + " / Skipped: " + row.uses.joinIntoString(", "));
        plan.dependencies.push_back(std::move(row));
    }
    for (const auto& track : source.tracks)
        if (included.contains(track.id))
        {
            plan.tracks.push_back(track.id);
            if (track.id == source.hardwareInsert.track)
                plan.warnings.add(track.name + " / Hardware insert and calibration skipped. Print the return in the source project to keep its sound.");
            if (track.isGroup)
            {
                juce::StringArray omitted;
                for (const auto& contributor : source.tracks)
                    if (!included.contains(contributor.id) &&
                        (contributor.outputGroup == track.id || contributor.sendGainTo(track.id) > 0))
                        omitted.add(contributor.name);
                if (!omitted.isEmpty()) plan.warnings.add(track.name + " / Unselected bus feeds: " + omitted.joinIntoString(", "));
            }
            if (track.mix.sharedReverbSend > 0 || track.mix.sharedDelaySend > 0)
                plan.warnings.add(track.name + (options.sharedReturns ? " / Uses destination shared returns." : " / Shared returns skipped."));
        }
    if (source.bpm != destination.bpm || source.tempoChanges != destination.tempoChanges || source.signature != destination.signature)
        plan.warnings.add("Tempo differs. Audio positions and automation keep seconds. MIDI follows the destination tempo in beats.");
    return plan;
}
}
