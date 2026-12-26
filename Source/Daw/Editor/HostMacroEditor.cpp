#include "Editor.h"
#include "../HostMacroView.h"

namespace studio::app
{
namespace
{
std::vector<HostMacroView::ChannelChoice> choicesFor(const Arrangement& project, const juce::Uuid& bank)
{
    std::vector<HostMacroView::ChannelChoice> choices;
    const auto add = [&](const Track& track, bool master) {
        auto& choice = choices.emplace_back();
        choice.name = track.name;
        for (const auto field : hostMixerTargets)
            choice.targets.push_back({mixerTarget(master ? juce::Uuid::null() : track.id, field),
                                      tr(automationFields[static_cast<size_t>(field)].label)});
        const auto addDevice = [&](const PluginSlot& slot, int insert) {
            if (!slot.live || track.frozen) return;
            const auto prefix = insertDisplayName(slot);
            for (const auto& parameter : slot.live->automatableParameters())
                choice.targets.push_back({deviceTarget(makePluginLaneKey(track, insert, parameter.id)), prefix + " / " + parameter.name});
        };
        if (track.instrument) addDevice(*track.instrument, -1);
        for (int i = 0; i < static_cast<int>(track.plugins.size()); ++i) addDevice(track.plugins[static_cast<size_t>(i)], i);
    };
    const auto selected = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& track) { return track.id == bank; });
    if (selected != project.tracks.end()) add(*selected, false);
    for (const auto& track : project.tracks)
        if (track.id != bank) add(track, false);
    add(project.master, true);
    return choices;
}
}

void Editor::showHostMacros()
{
    const auto track = selectedTrackData();
    if (!track || !enabledCommand(trackHostMacros)) return;
    const auto id = track->id;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    auto form = std::make_unique<HostMacroView>(track->name, appPreferences.surface.input.isNotEmpty());
    form->read = [safe, id] { return safe ? safe->session.hostMacroBank(id) : std::optional<HostMacroBank>{}; };
    form->targetChoices = [safe, id] { return safe ? choicesFor(safe->session.arrangement(), id) : std::vector<HostMacroView::ChannelChoice>{}; };
    form->targetStatus = [safe](const AutomationTargetId& target) {
        if (!safe) return AutomationTargetStatus::missingChannel;
        const auto project = safe->session.arrangement();
        const auto resolved = AutomationTargetRegistry(project).resolve(target);
        if (resolved.available() && target.kind == AutomationTargetKind::device)
        {
            const auto* owner = studio::automationTrack(project, resolved.device.track);
            const auto* slot = owner ? pluginAutomationSlot(*owner, resolved.device.insert) : nullptr;
            if (!slot || owner->frozen || slot->bypassed || (resolved.device.insert >= 0 && !owner->mix.effectsEnabled))
                return AutomationTargetStatus::unavailableDevice;
        }
        return resolved.status;
    };
    form->write = [safe, id](const std::optional<HostMacroBank>& opening, HostMacroBank bank) {
        if (!safe || safe->projectOpenJob) return false;
        const auto revision = safe->session.revision();
        if (safe->session.hostMacroBank(id) != opening || !safe->session.setHostMacros(id, std::move(bank), revision)) return false;
        safe->refreshHostMacroMidi();
        safe->refreshDirty();
        return true;
    };
    form->move = [safe, id](size_t slot, float value, bool checkpoint) {
        if (!safe || safe->projectOpenJob || !safe->session.setHostMacroValue(id, slot, value, checkpoint)) return false;
        safe->refreshDirty();
        return true;
    };
    form->learn = [safe](bool active) {
        if (!safe) return;
        if (active && safe->surfaceWindow && safe->surfaceWindow->isCurrentlyModal()) return;
        safe->surfaceQueue.learn(active ? safe->appPreferences.surface.input : juce::String{}, active);
    };
    auto* view = form.get();
    launchLiveSoundTool("Host Macros", std::move(form), hostMacroWindow);
    view->sync();
}

void Editor::refreshHostMacroMidi()
{
    const auto revision = session.revision();
    if (hostMacroMidiRevision == revision) return;
    surfaceQueue.configureHostMacros(session.hostMacroMidiKeys());
    hostMacroMidiRevision = revision;
}

bool Editor::processHostMacroMidi(const SurfaceSignal& signal)
{
    if (signal.learned)
    {
        if (hostMacroWindow && hostMacroWindow->isShowing())
            static_cast<HostMacroView*>(hostMacroWindow->getContentComponent())->acceptMidi(signal.control);
        return false;
    }
    if (chooser || confirming || projectOpenJob || juce::Component::getCurrentlyModalComponent() != nullptr) return false;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto revision = session.revision();
    const auto checkpoint = hostMacroGestureKey != signal.control || now - hostMacroGestureTime > 350 || revision != hostMacroGestureRevision;
    const auto limit = signal.control.pitch ? 16383.f : 127.f;
    if (!session.receiveHostMacroMidi(signal.control, signal.value / limit, checkpoint)) return false;
    hostMacroGestureKey = signal.control;
    hostMacroGestureTime = now;
    hostMacroGestureRevision = session.revision();
    return true;
}
}
