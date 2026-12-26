#include "Editor.h"
#include "../HostModulationView.h"

namespace studio::app
{
namespace
{
std::vector<HostModulationView::Channel> choicesFor(const Arrangement& project, const juce::Uuid& preferred)
{
    std::vector<HostModulationView::Channel> choices;
    const auto add = [&](const Track& track, bool master) {
        auto& choice = choices.emplace_back(HostModulationView::Channel{master ? juce::Uuid::null() : track.id, track.name, {}});
        for (const auto field : hostMixerTargets)
            choice.targets.push_back({mixerTarget(choice.id, field), tr(automationFields[static_cast<size_t>(field)].label)});
        const auto device = [&](const PluginSlot& slot, int insert) {
            if (!slot.live || track.frozen) return;
            const auto label = insertDisplayName(slot);
            for (const auto& parameter : slot.live->automatableParameters())
                choice.targets.push_back({deviceTarget(makePluginLaneKey(track, insert, parameter.id)), label + " / " + parameter.name});
        };
        if (track.instrument) device(*track.instrument, -1);
        for (int i = 0; i < static_cast<int>(track.plugins.size()); ++i) device(track.plugins[static_cast<size_t>(i)], i);
    };
    const auto first = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& track) { return track.id == preferred; });
    if (first != project.tracks.end()) add(*first, false);
    for (const auto& track : project.tracks)
        if (track.id != preferred) add(track, false);
    add(project.master, true);
    return choices;
}

bool availableTarget(const Arrangement& project, const HostModulationSource& source, const AutomationTargetId& id)
{
    const auto resolved = AutomationTargetRegistry(project).resolve(id);
    if (!resolved.available()) return false;
    if (id.kind == AutomationTargetKind::device)
    {
        const auto* track = studio::automationTrack(project, resolved.device.track);
        const auto* slot = track ? pluginAutomationSlot(*track, resolved.device.insert) : nullptr;
        if (!slot || slot->bypassed || track->frozen || (resolved.device.insert >= 0 && !track->mix.effectsEnabled)) return false;
        if (source.kind != HostModulationKind::follower) return true;
        const auto channel = resolved.device.track < 0 ? juce::Uuid::null() : track->id;
        return resolved.device.insert >= 0 && channel == source.followerChannel;
    }
    const auto field = std::find_if(hostMixerTargets.begin(), hostMixerTargets.end(), [&](AutomationParameter parameter) {
        return id.parameter == automationFields[static_cast<size_t>(parameter)].property;
    });
    if (field == hostMixerTargets.end()) return false;
    const auto channel = id.channel == project.master.id ? juce::Uuid::null() : id.channel;
    const auto found = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& track) { return track.id == channel; });
    const auto* owner = channel.isNull() ? &project.master : found != project.tracks.end() ? &*found : nullptr;
    return owner && hostModulationNativeTarget(*owner, *field) &&
        (source.kind != HostModulationKind::follower || channel == source.followerChannel);
}
}

void Editor::showHostModulation()
{
    if (!enabledCommand(trackHostModulation)) return;
    const auto project = std::make_shared<const Arrangement>(session.arrangement());
    const auto track = selectedTrackData();
    auto form = std::make_unique<HostModulationView>(project->hostModulation ? *project->hostModulation : HostModulationGraph{},
        choicesFor(*project, track ? track->id : juce::Uuid::null()));
    form->available = [project](const HostModulationSource& source, const AutomationTargetId& id) {
        return availableTarget(*project, source, id);
    };
    form->refreshStatus();
    form->submit = [safe = juce::Component::SafePointer<Editor>(this), revision = project->revision](HostModulationGraph graph) {
        if (!safe || !safe->session.setHostModulation(std::move(graph), revision)) return false;
        safe->refreshDirty();
        return true;
    };
    auto* dialog = launchSettingsDialog(std::move(form), *this, tr("Host Modulation"));
    dialog->setComponentID("host-modulation-window");
}
}
