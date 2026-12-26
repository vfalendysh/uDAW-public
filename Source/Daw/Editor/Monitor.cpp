#include "Editor.h"
#include "../CueMixView.h"

namespace studio::app
{
std::array<juce::String, CueSend::pairCount> Editor::cueOutputPairs(bool advanced) const
{
    std::array<juce::String, CueSend::pairCount> outputs {};
    if (advanced)
    {
        outputs.fill(tr("Playback is routed by Output Control."));
        return outputs;
    }
    outputs.fill(tr("Enable another output pair in Playback settings."));
    if (auto* device = devices.getCurrentAudioDevice(); device && device->isOpen())
    {
        const auto enabled = device->getActiveOutputChannels();
        const auto channelNames = device->getOutputChannelNames();
        juce::StringArray active;
        for (int channel = enabled.findNextSetBit(0); channel >= 0; channel = enabled.findNextSetBit(channel + 1))
            active.add(channel < channelNames.size() ? channelNames[channel] : juce::String(channel + 1));
        for (size_t pair = 0; pair < outputs.size(); ++pair)
        {
            const auto first = 2 + 2 * static_cast<int>(pair);
            if (first + 1 < active.size()) outputs[pair] = active[first] + " / " + active[first + 1];
        }
    }
    return outputs;
}

void Editor::showCueMixes()
{
    if (!enabledCommand(viewCueMixes)) return;
    const auto project = session.arrangement();
    auto form = std::make_unique<CueMixView>(project, cueOutputPairs(session.monitorSnapshot().advanced));
    const juce::Component::SafePointer<Editor> safe(this);
    const juce::Component::SafePointer<CueMixView> view(form.get());
    form->monitor.read = [safe, view] {
        auto* editor = safe.getComponent();
        if (!editor) return MonitorSnapshot{};
        auto snapshot = editor->session.monitorSnapshot();
        if (auto* content = view.getComponent()) content->updateCueOutputs(editor->cueOutputPairs(snapshot.advanced));
        return snapshot;
    };
    form->monitor.channelNames = [safe] {
        if (auto* editor = safe.getComponent())
            if (auto* device = editor->devices.getCurrentAudioDevice()) return device->getOutputChannelNames();
        return juce::StringArray{};
    };
    form->monitor.setControls = [safe](MonitorControls controls) {
        if (auto* editor = safe.getComponent()) editor->session.setMonitorControls(controls);
    };
    form->monitor.selectOutput = [safe](MonitorDestinationChoice choice) {
        if (auto* editor = safe.getComponent()) editor->session.setMonitorDestination(std::move(choice));
    };
    form->monitor.selectReference = [safe](bool reference) {
        if (auto* editor = safe.getComponent())
        {
            editor->session.setMonitorReference(reference);
            editor->updateMixerReference();
        }
    };
    form->monitor.setupReference = [safe, view] {
        if (auto* content = view.getComponent())
            if (auto* dialog = content->findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState(0);
        juce::MessageManager::callAsync([safe] {
            if (auto* editor = safe.getComponent()) editor->selectMixerReference();
        });
    };
    form->onApply = [safe, revision = project.revision](std::span<const Track> tracks, CueMasters masters) {
        auto* editor = safe.getComponent();
        if (!editor) return false;
        if (!editor->session.setCueMixes(tracks, masters, revision)) return false;
        if (editor->session.revision() != revision) editor->midiEdited();
        return true;
    };
    form->monitor.refresh();
    launchRecordingEdit("Monitor and cue mixes", std::move(form));
}
}
