#include "AutomationTargets.h"
#include "PluginHost.h"
#include "Session.h"

namespace studio
{
namespace
{
constexpr std::array macroIds {"brightness", "motion", "ambience", "punch"};

int trackFor(const Arrangement& project, const juce::Uuid& id)
{
    if (id.isNull() || id == project.master.id) return -1;
    const auto found = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const Track& track) { return track.id == id; });
    return found == project.tracks.end() ? -2 : static_cast<int>(found - project.tracks.begin());
}

int slotFor(const Track& track, const juce::Uuid& id)
{
    if (track.instrument && track.instrument->id == id) return -1;
    const auto found = std::find_if(track.plugins.begin(), track.plugins.end(),
        [&](const PluginSlot& slot) { return slot.id == id; });
    return found == track.plugins.end() ? -2 : static_cast<int>(found - track.plugins.begin());
}

AutomationTargetStatus deviceStatus(const PluginSlot* slot, const juce::String& parameter)
{
    if (!slot) return AutomationTargetStatus::missingDevice;
    if (!slot->live) return AutomationTargetStatus::unavailableDevice;
    return slot->live->hasAutomationParameter(parameter) ? AutomationTargetStatus::available : AutomationTargetStatus::missingParameter;
}
}

AutomationTargetId mixerTarget(const juce::Uuid& channel, AutomationParameter parameter)
{
    const auto index = static_cast<size_t>(parameter);
    return {AutomationTargetKind::mixer, channel, juce::Uuid::null(),
        index < automationFields.size() ? juce::String(automationFields[index].property) : juce::String{}};
}

AutomationTargetId patchMacroTarget(const juce::Uuid& channel, size_t axis)
{
    return {AutomationTargetKind::patchMacro, channel, juce::Uuid::null(),
        axis < macroIds.size() ? juce::String(macroIds[axis]) : juce::String{}};
}

AutomationTargetId deviceTarget(const PluginLaneKey& key)
{
    return {AutomationTargetKind::device, key.track, key.slot, key.parameter};
}

AutomationValueRange mixerTargetRange(AutomationParameter parameter)
{
    const auto index = static_cast<size_t>(parameter);
    if (index >= automationFields.size()) return {};
    const auto& field = automationFields[index];
    return {field.low, field.high, automationBaseline(MixSettings{}, parameter), 0};
}

AutomationValueRange patchMacroRange(size_t axis)
{
    const PatchMacros defaults;
    return {0, 1, axis < defaults.values.size() ? defaults.values[axis] : 0.f, 0};
}

const Track* automationTrack(const Arrangement& project, int index)
{
    if (index == -1) return &project.master;
    return juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())) ?
        &project.tracks[static_cast<size_t>(index)] : nullptr;
}

Track* automationTrack(Arrangement& project, int index)
{
    if (index == -1) return &project.master;
    return juce::isPositiveAndBelow(index, static_cast<int>(project.tracks.size())) ?
        &project.tracks[static_cast<size_t>(index)] : nullptr;
}

PluginAutomationAddress locatePluginAutomation(const Arrangement& project, const PluginLaneKey& key)
{
    const auto trackIndex = trackFor(project, key.track);
    if (const auto* owner = automationTrack(project, trackIndex))
    {
        if (key.slot.isNull())
            return pluginAutomationSlot(*owner, key.insert) ? PluginAutomationAddress{trackIndex, key.insert} : PluginAutomationAddress{};
        if (const auto index = slotFor(*owner, key.slot); index >= -1)
            return {trackIndex, index};
    }
    if (key.slot.isNull()) return {};
    // A device can move to another channel. Do not bind an ambiguous fallback
    // if a legacy project contains the same identity on more than one channel.
    PluginAutomationAddress result;
    for (int index = -1; index < static_cast<int>(project.tracks.size()); ++index)
        if (const auto insert = slotFor(*automationTrack(project, index), key.slot); insert >= -1)
        {
            if (result.found()) return {};
            result = {index, insert};
        }
    return result;
}

const PluginSlot* resolvePluginAutomation(const Arrangement& project, const PluginLaneKey& key)
{
    const auto address = locatePluginAutomation(project, key);
    const auto* owner = automationTrack(project, address.track);
    return owner ? pluginAutomationSlot(*owner, address.insert) : nullptr;
}

PluginSlot* resolvePluginAutomation(Arrangement& project, const PluginLaneKey& key)
{
    const auto address = locatePluginAutomation(project, key);
    auto* owner = automationTrack(project, address.track);
    return owner ? pluginAutomationSlot(*owner, address.insert) : nullptr;
}

PluginLaneKey makePluginLaneKey(const Track& track, int insert, const juce::String& parameter)
{
    const auto* slot = pluginAutomationSlot(track, insert);
    return {track.id, insert, parameter, slot ? slot->id : juce::Uuid::null()};
}

AutomationTargetStatus AutomationTargetRegistry::status(const PluginLaneKey& key) const
{
    return deviceStatus(resolvePluginAutomation(project, key), key.parameter);
}

AutomationTarget AutomationTargetRegistry::resolve(const AutomationTargetId& id) const
{
    AutomationTarget result;
    if (id.kind == AutomationTargetKind::device)
    {
        if (id.slot.isNull()) { result.status = AutomationTargetStatus::missingDevice; return result; }
        result.device = locatePluginAutomation(project, {id.channel, -1, id.parameter, id.slot});
        const auto* owner = automationTrack(project, result.device.track);
        const auto* slot = owner ? pluginAutomationSlot(*owner, result.device.insert) : nullptr;
        result.status = deviceStatus(slot, id.parameter);
        if (result.available())
        {
            if (const auto parameter = slot->live->describeAutomationParameter(id.parameter))
            {
                result.range = {0, 1, parameter->defaultValue, parameter->steps};
                result.label = parameter->name;
                result.unit = parameter->unit;
                result.displayValue = parameter->displayValue;
                result.base = parameter->value;
            }
            else result.status = AutomationTargetStatus::missingParameter;
        }
        else if (slot)
        {
            const auto lane = std::find_if(slot->timelineLanes.begin(), slot->timelineLanes.end(),
                [&](const auto& candidate) { return candidate.id == id.parameter; });
            result.label = lane == slot->timelineLanes.end() ? id.parameter : lane->name;
            if (lane != slot->timelineLanes.end()) result.base = lane->baseline;
        }
        return result;
    }

    const auto* owner = automationTrack(project, trackFor(project, id.channel));
    if (!owner) return result;
    result.status = AutomationTargetStatus::missingParameter;
    if (id.kind == AutomationTargetKind::mixer)
    {
        const auto field = std::find_if(automationFields.begin(), automationFields.end(),
            [&](const AutomationField& candidate) { return id.parameter == candidate.property; });
        if (field == automationFields.end()) return result;
        const auto index = static_cast<AutomationParameter>(field - automationFields.begin());
        result.status = AutomationTargetStatus::available;
        result.range = mixerTargetRange(index);
        result.label = field->label;
        result.base = index == AutomationParameter::gain ? owner->mix.gain : automationBaseline(owner->mix, index);
        return result;
    }
    const auto macro = std::find_if(macroIds.begin(), macroIds.end(), [&](const char* key) { return id.parameter == key; });
    if (macro == macroIds.end() || owner->isGroup || owner == &project.master) return result;
    const auto axis = static_cast<size_t>(macro - macroIds.begin());
    result.range = patchMacroRange(axis);
    result.label = PatchMacros::names[axis];
    result.base = owner->patchMacros ? owner->patchMacros->values[axis] : result.range.defaultValue;
    result.status = AutomationTargetStatus::available;
    return result;
}
}
