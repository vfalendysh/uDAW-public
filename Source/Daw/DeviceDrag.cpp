#include "DeviceDrag.h"
#include "PluginHost.h"
#include "SidechainRouting.h"
#include <tuple>

namespace studio
{
juce::var DeviceDrag::encode() const
{
    return juce::Array<juce::var>{"uDAW device 1", editor.toString(), track.toString(), slot.toString(),
        juce::String(revision), juce::String(stateVersion),
        plugin ? plugin->createXml()->toString() : juce::String{}};
}

std::optional<DeviceDrag> DeviceDrag::decode(const juce::var& payload)
{
    const auto* parts = payload.getArray();
    if (!parts || parts->size() != 7 || (*parts)[0].toString() != "uDAW device 1")
        return {};
    DeviceDrag result;
    result.editor = juce::Uuid((*parts)[1].toString());
    result.track = juce::Uuid((*parts)[2].toString());
    result.slot = juce::Uuid((*parts)[3].toString());
    result.revision = static_cast<uint64_t>((*parts)[4].toString().getLargeIntValue());
    result.stateVersion = static_cast<uint64_t>((*parts)[5].toString().getLargeIntValue());
    const auto description = (*parts)[6].toString();
    if (result.editor.isNull()) return {};
    if (description.isNotEmpty())
    {
        auto xml = juce::parseXML(description);
        juce::PluginDescription plugin;
        if (!result.track.isNull() || !result.slot.isNull() || !xml || !plugin.loadFromXml(*xml)) return {};
        result.plugin = std::move(plugin);
    }
    else if (result.track.isNull() || result.slot.isNull()) return {};
    return result;
}

DeviceDropPlan planDeviceDrop(const Arrangement& project, const DeviceDrag& source, const DeviceDrop& drop, bool captureCopy)
{
    const auto failure = [](const char* message) {
        DeviceDropPlan plan;
        plan.error = message;
        return plan;
    };
    if (source.revision != project.revision)
        return failure("The project changed during the drag. Try again.");
    const auto channel = [&](const juce::Uuid& id) -> std::pair<int, const Track*> {
        if (project.master.id == id) return {-1, &project.master};
        const auto it = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& t) { return t.id == id; });
        return {static_cast<int>(it - project.tracks.begin()), it == project.tracks.end() ? nullptr : &*it};
    };
    const auto [targetIndex, target] = channel(drop.track);
    const auto writable = [](const Track* track) { return track && !track->frozen && track->editLock == EditLock::none; };
    if (!writable(target)) return failure("This track's inserts are locked or unavailable.");

    const Track* origin = nullptr;
    int originIndex = -1, from = -1;
    PluginSlot device;
    if (source.plugin)
    {
        if (source.plugin->isInstrument)
            return failure("Instruments cannot be dropped into an effects rack. Use the instrument selector on a MIDI track.");
        device.name = source.plugin->name;
        if (captureCopy) device.description = source.plugin->createXml()->toString();
    }
    else
    {
        std::tie(originIndex, origin) = channel(source.track);
        if (!writable(origin)) return failure("The source rack is locked or unavailable.");
        const auto found = std::find_if(origin->plugins.begin(), origin->plugins.end(), [&](const PluginSlot& slot) { return slot.id == source.slot; });
        if (found == origin->plugins.end() || (found->live && found->live->changes() != source.stateVersion))
            return failure("The source insert changed during the drag. Try again.");
        from = static_cast<int>(found - origin->plugins.begin());
        device = *found;
        if (device.live && device.live->description().isInstrument)
            return failure("Instruments cannot be dropped into an effects rack.");
        if (!device.sidechainSource.isNull() && origin != target &&
            std::none_of(project.tracks.begin(), project.tracks.end(), [&](const Track& track) {
                return track.id == device.sidechainSource && track.id != target->id && (track.acceptsAudio() || track.isGroup);
            }))
            return failure("The destination would make this insert's sidechain invalid.");
    }

    if (origin && origin != target)
    {
        auto edited = project.tracks;
        auto master = project.master;
        auto& destination = targetIndex < 0 ? master : edited[static_cast<size_t>(targetIndex)];
        if (!drop.copy)
        {
            auto& sourceChannel = originIndex < 0 ? master : edited[static_cast<size_t>(originIndex)];
            sourceChannel.plugins.erase(sourceChannel.plugins.begin() + from);
        }
        destination.plugins.push_back(device);
        if (!sidechainRoutingValid(edited, master))
            return failure("This destination would create a sidechain feedback loop.");
    }

    const bool sameRack = origin == target;
    const bool grow = source.plugin || drop.copy || !sameRack;
    if (grow && target->plugins.size() >= PluginRuntime::maxSlots)
        return failure("The destination rack has no free insert slots.");
    const auto anchor = std::find_if(target->plugins.begin(), target->plugins.end(), [&](const PluginSlot& slot) { return slot.id == drop.anchor; });
    int to = static_cast<int>(anchor - target->plugins.begin());
    if (drop.placement != DevicePlacement::append && anchor == target->plugins.end())
        return failure("The destination insert changed during the drag. Try again.");

    const bool swap = drop.placement == DevicePlacement::swap && sameRack && !drop.copy;
    if (drop.placement == DevicePlacement::after) ++to;
    if (sameRack && !drop.copy)
    {
        if (!swap && from < to) --to;
        if (from == to) return failure("The insert is already in that position.");
    }

    DeviceDropPlan plan;
    if (!captureCopy) return plan;
    plan.edits.revision = project.revision;
    const auto editChain = [](int index, const Track& track) {
        InsertChainEdit edit{index, track.id, track.plugins, track.plugins};
        for (const auto& slot : track.plugins)
            if (slot.live) edit.pluginVersions.emplace_back(slot.live, slot.live->changes());
        return edit;
    };
    auto targetEdit = editChain(targetIndex, *target);
    if (origin && !sameRack)
    {
        auto originEdit = editChain(originIndex, *origin);
        if (!drop.copy) originEdit.after.erase(originEdit.after.begin() + from);
        // A copy still guards the source chain and parameter versions at commit.
        plan.edits.insertChains.push_back(std::move(originEdit));
    }
    if (swap)
        std::swap(targetEdit.after[static_cast<size_t>(from)], targetEdit.after[static_cast<size_t>(to)]);
    else
    {
        if (sameRack && !drop.copy) targetEdit.after.erase(targetEdit.after.begin() + from);
        const auto needsLoad = source.plugin.has_value() || (drop.copy && device.live != nullptr);
        if (drop.copy && !source.plugin)
        {
            device.id = juce::Uuid{};
            if (device.live)
            {
                device.savedState = std::make_shared<juce::MemoryBlock>(device.live->captureState());
                device.vst3Preset.reset();
                device.live.reset();
            }
            else
            {
                if (device.savedState) device.savedState = std::make_shared<juce::MemoryBlock>(*device.savedState);
                if (device.vst3Preset) device.vst3Preset = std::make_shared<juce::MemoryBlock>(*device.vst3Preset);
            }
            device.automation.clear();
            device.timelineLanes.clear();
            device.reloadInHistory = false;
        }
        if (std::any_of(targetEdit.after.begin(), targetEdit.after.end(), [&](const auto& slot) { return slot.id == device.id; }))
            device.id = juce::Uuid{};
        if (needsLoad)
        {
            plan.load = device;
            plan.chainToLoad = static_cast<int>(plan.edits.insertChains.size());
            plan.slotToLoad = to;
        }
        targetEdit.after.insert(targetEdit.after.begin() + to, std::move(device));
    }
    plan.edits.insertChains.push_back(std::move(targetEdit));
    return plan;
}
}
