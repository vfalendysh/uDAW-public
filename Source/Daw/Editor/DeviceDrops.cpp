#include "Editor.h"
#include "../PluginLoading.h"

namespace studio::app
{
juce::var Editor::startDeviceDrag(const juce::Uuid& track, const juce::Uuid& slot) const
{
    const auto project = session.arrangement();
    const auto found = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& row) { return row.id == track; });
    const auto* owner = track == project.master.id ? &project.master : found == project.tracks.end() ? nullptr : &*found;
    if (!owner) return {};
    const auto device = std::find_if(owner->plugins.begin(), owner->plugins.end(), [&](const PluginSlot& row) { return row.id == slot; });
    if (device == owner->plugins.end()) return {};
    return DeviceDrag{deviceDragOwner, track, slot, project.revision, device->live ? device->live->changes() : 0}.encode();
}

juce::String Editor::checkDeviceDrop(const Arrangement& project, const DeviceDrag& source, const DeviceDrop& target) const
{
    if (source.editor != deviceDragOwner || editorClosing || projectOpenJob || writingProject || confirming || chooser ||
        settingsWindow || session.hasRecording() || takeFinishThread.joinable() ||
        isCurrentlyBlockedByAnotherModalComponent())
        return "Finish the current edit before dropping a device.";
    if (source.plugin && !PluginCatalog::isEnabled(*source.plugin)) return unavailableInsert;
    const auto editing = [&](const Track& track) {
        return (track.id == source.track || track.id == target.track) &&
            std::any_of(track.plugins.begin(), track.plugins.end(), [](const PluginSlot& slot) {
                return slot.live && HostedPluginWindow::isOpen(*slot.live);
            });
    };
    if (editing(project.master) || std::any_of(project.tracks.begin(), project.tracks.end(), editing))
        return "Close the plug-in editor before changing this rack.";
    return planDeviceDrop(project, source, target, false).error;
}

juce::String Editor::receiveDeviceDrop(const DeviceDrag& source, const DeviceDrop& target, bool commit)
{
    const auto error = checkDeviceDrop(session.arrangement(), source, target);
    if (!commit) return error;
    if (error.isNotEmpty())
    {
        setStatus(error);
        return error;
    }
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Editor>(this), source, target] {
        if (safe) safe->applyDeviceDrop(source, target);
    });
    return {};
}

void Editor::applyDeviceDrop(const DeviceDrag& source, const DeviceDrop& target)
{
    const auto project = session.arrangement();
    if (const auto error = checkDeviceDrop(project, source, target); error.isNotEmpty()) return setStatus(error);
    auto plan = planDeviceDrop(project, source, target);
    if (plan.error.isNotEmpty()) return setStatus(plan.error);
    const auto rate = session.sampleRate();
    const auto finish = [safe = juce::Component::SafePointer<Editor>(this), source, target, rate]
                        (DeviceDropPlan work, PluginSlot loaded, const juce::String& error) {
        if (!safe) return;
        if (error.isNotEmpty()) return safe->setStatus(error);
        if (safe->session.sampleRate() != rate || safe->checkDeviceDrop(safe->session.arrangement(), source, target).isNotEmpty())
            return safe->setStatus("The project changed while preparing the insert.");
        if (work.chainToLoad >= 0)
            work.edits.insertChains[static_cast<size_t>(work.chainToLoad)].after[static_cast<size_t>(work.slotToLoad)] = std::move(loaded);
        if (!safe->session.applyProjectEdits(work.edits))
            return safe->setStatus("Could not apply the insert drop. Check routing, plug-in delay and any pending edits.");
        safe->refreshDirty();
        safe->updateControls();
        safe->timeline.repaint();
        safe->setStatus(source.plugin ? "Effect added." : target.copy ? "Insert copied." : "Insert moved.");
    };
    if (!plan.load)
    {
        finish(std::move(plan), {}, {});
        return;
    }
    auto loading = std::move(*plan.load);
    plan.load.reset();
    const auto safe = juce::Component::SafePointer<Editor>(this);
    if (!loadPluginAsync(std::move(loading), rate, false, [safe] { return safe && !safe->editorClosing; },
        [finish, plan = std::move(plan)](PluginSlot loaded, juce::String error) mutable {
            finish(std::move(plan), std::move(loaded), error);
        }))
        setStatus("Could not start plug-in loading.");
}
}
