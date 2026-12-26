#pragma once

#include "AutomationValues.h"
#include "PluginAutomation.h"

struct Arrangement;
struct Track;
struct PluginSlot;

namespace studio
{
enum class AutomationTargetKind { mixer, device, patchMacro };
enum class AutomationTargetStatus { available, missingChannel, missingDevice, unavailableDevice, missingParameter };

struct AutomationTargetId
{
    AutomationTargetKind kind = AutomationTargetKind::mixer;
    juce::Uuid channel{juce::Uuid::null()}; // Null denotes the project Master.
    juce::Uuid slot{juce::Uuid::null()};
    juce::String parameter;
    bool operator==(const AutomationTargetId&) const = default;
};

struct PluginAutomationAddress
{
    int track = -2; // -1 denotes Master, -2 denotes an unresolved channel.
    int insert = -1; // -1 denotes the instrument.
    bool found() const noexcept { return track >= -1; }
};

struct AutomationTarget
{
    AutomationTargetStatus status = AutomationTargetStatus::missingChannel;
    AutomationValueRange range;
    juce::String label, unit, displayValue;
    float base = 0; // Native units for mixer and macro targets; normalized for devices.
    PluginAutomationAddress device;
    bool available() const noexcept { return status == AutomationTargetStatus::available; }
};

AutomationTargetId mixerTarget(const juce::Uuid& channel, AutomationParameter);
AutomationTargetId patchMacroTarget(const juce::Uuid& channel, size_t axis);
AutomationTargetId deviceTarget(const PluginLaneKey&);
AutomationValueRange mixerTargetRange(AutomationParameter);
AutomationValueRange patchMacroRange(size_t axis);

Track* automationTrack(Arrangement&, int index);
const Track* automationTrack(const Arrangement&, int index);
PluginAutomationAddress locatePluginAutomation(const Arrangement&, const PluginLaneKey&);
const PluginSlot* resolvePluginAutomation(const Arrangement&, const PluginLaneKey&);
PluginSlot* resolvePluginAutomation(Arrangement&, const PluginLaneKey&);
PluginLaneKey makePluginLaneKey(const Track&, int insert, const juce::String& parameter);

// Snapshot-scoped registry. Hold a stable target ID across project mutations,
// then resolve it again using the current arrangement.
class AutomationTargetRegistry
{
public:
    explicit AutomationTargetRegistry(const Arrangement& snapshot) : project(snapshot) {}
    AutomationTarget resolve(const AutomationTargetId&) const;
    AutomationTargetStatus status(const PluginLaneKey&) const;

private:
    const Arrangement& project;
};
}
