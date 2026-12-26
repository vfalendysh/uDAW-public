#pragma once

#include "../PluginHost.h"
#include "../../Shared/Ui/UiLanguage.h"
#include <algorithm>
#include <exception>
#include <optional>
#include <string_view>

namespace udaw::project
{
bool hasVst3ComponentPayload(const juce::MemoryBlock&);

struct PluginCaptureError final : std::exception
{
    explicit PluginCaptureError(const juce::String& name)
        : message(studio::trf("Could not capture plug-in state for {0}.", {name})) {}

    juce::String message;
};

struct CapturedPlugin
{
    PluginRuntime::ProjectState data;
    juce::PluginDescription description;
    std::optional<bool> hasNativePayload {};
};

inline bool hasNativePluginPayload(const juce::MemoryBlock& state, bool vst3)
{
    if (state.isEmpty()) return false;
    if (!vst3) return true;

    // JUCE writes component and controller state first. Their length-prefixed
    // text begins within this prefix, even when later data is hundreds of MiB.
    constexpr size_t prefixBytes = 512;
    const std::string_view prefix(static_cast<const char*>(state.getData()), std::min(state.getSize(), prefixBytes));
    const auto root = prefix.find("<VST3PluginState");
    if (root == std::string_view::npos) return true; // Keep opaque native states.
    for (const std::string_view tag : {"<IComponent>", "<IEditController>"})
        if (const auto position = prefix.find(tag, root); position != std::string_view::npos)
        {
            const auto payload = prefix.substr(position + tag.size());
            if (!payload.empty() && payload.front() >= '1' && payload.front() <= '9') return true;
        }
    return false;
}

inline void validatePluginCapture(const PluginSlot& slot, CapturedPlugin& capture)
{
    if (!slot.savedState && !slot.vst3Preset) return;
    const auto usablePreset = [&](const juce::MemoryBlock& preset) {
        return preset.getSize() <= PluginRuntime::maxPresetBytes && slot.vst3ClassId.isNotEmpty() &&
               PluginRuntime::presetClassId(preset) == slot.vst3ClassId;
    };
    if (usablePreset(capture.data.preset) && hasVst3ComponentPayload(capture.data.preset)) return;
    const bool vst3 = capture.description.pluginFormatName == "VST3";
    if (!capture.hasNativePayload)
        capture.hasNativePayload = hasNativePluginPayload(capture.data.state, vst3);
    if (*capture.hasNativePayload) return;
    if ((slot.vst3Preset && usablePreset(*slot.vst3Preset)) ||
        (slot.savedState && hasNativePluginPayload(*slot.savedState, vst3)))
        throw PluginCaptureError(slot.name);
}

// Both calls enter third-party code. A partial capture must never replace a
// project or reach the file worker as a plug-in with empty state.
inline CapturedPlugin capturePlugin(const PluginSlot& slot, bool includePreset)
{
    if (!slot.live) return {};
    try
    {
        return {slot.live->captureProjectState(includePreset), slot.live->description()};
    }
    catch (...)
    {
        throw PluginCaptureError(slot.name);
    }
}
}
