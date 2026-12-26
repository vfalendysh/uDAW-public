#include "../Session.h"
#include "../HardwareInsertEngine.h"
#include "../PluginHost.h"
#include <utility>

namespace
{
using studio::MonitorRoute;
using studio::resolveMonitorRoute;

std::shared_ptr<PluginRuntime> referenceFor(const Track& master)
{
    if (!master.mix.effectsEnabled) return {};
    for (auto slot = master.plugins.rbegin(); slot != master.plugins.rend(); ++slot)
        if (slot->live && slot->live->isReferenceMonitor())
            return slot->bypassed ? nullptr : slot->live;
    return {};
}
}

studio::MonitorSnapshot Session::monitorSnapshot() const
{
    studio::MonitorSnapshot snapshot;
    std::shared_ptr<PluginRuntime> reference;
    bool suspended = false;
    {
        const std::scoped_lock lock(mutex);
        const auto current = resolveMonitorRoute(state, hardwareOutputs, monitorDeviceChannels,
                                                 clickSettings.separateOutput, monitorChoice);
        snapshot.controls = monitorControls;
        snapshot.requested = monitorChoice;
        if (monitorDeviceChannels > 0) snapshot.device = hardwareOutputs.device;
        const auto physical = hardwareOutputs.physicalFor(current.output);
        if (hardwareOutputs.outputFor(physical, monitorDeviceChannels) == current.output)
            snapshot.effectivePair = physical;
        snapshot.advanced = hardwareOutputs.uses(state.outputControl);
        snapshot.available = current.output >= 0;
        snapshot.stereo = current.stereo;
        snapshot.fallback = current.fallback;
        for (int first = 0; first < OutputControl::maxChannels; first += 2)
        {
            if (hardwareOutputs.outputFor(first, monitorDeviceChannels) < 0 ||
                (first == state.hardwareInsert.send && (hardwareInsert->armed || hardwareInsert->probing))) continue;
            if (!resolveMonitorRoute(state, hardwareOutputs, monitorDeviceChannels, clickSettings.separateOutput,
                                     {hardwareOutputs.device, first}).fallback)
                snapshot.pairs.push_back(first);
        }
        reference = referenceFor(state.master);
        suspended = monitorReferenceSuspended || current.fallback;
    }
    if (reference)
        if (const auto listening = reference->referenceListening())
            snapshot.reference = *listening && !suspended && snapshot.stereo;
    return snapshot;
}

void Session::setMonitorControls(studio::MonitorControls controls)
{
    const std::scoped_lock lock(mutex);
    monitorControls = controls;
}

bool Session::setMonitorDestination(studio::MonitorDestinationChoice choice)
{
    const std::scoped_lock lock(mutex);
    if (choice.firstChannel >= 0)
    {
        const auto next = resolveMonitorRoute(state, hardwareOutputs, monitorDeviceChannels,
                                              clickSettings.separateOutput, choice);
        if (next.fallback || (choice.firstChannel == state.hardwareInsert.send &&
                              (hardwareInsert->armed || hardwareInsert->probing)))
            return false;
    }
    else
        choice = {};
    monitorChoice = std::move(choice);
    return true;
}

std::optional<bool> Session::monitorReference() const
{
    std::shared_ptr<PluginRuntime> reference;
    bool suspended = false;
    {
        const std::scoped_lock lock(mutex);
        reference = referenceFor(state.master);
        suspended = monitorReferenceSuspended ||
            resolveMonitorRoute(state, hardwareOutputs, monitorDeviceChannels, clickSettings.separateOutput, monitorChoice).fallback;
    }
    if (reference)
        if (const auto listening = reference->referenceListening())
            return *listening && !suspended;
    return std::nullopt;
}

bool Session::setMonitorReference(bool listen)
{
    std::shared_ptr<PluginRuntime> reference;
    {
        const std::scoped_lock lock(mutex);
        if (listen && resolveMonitorRoute(state, hardwareOutputs, monitorDeviceChannels,
                                          clickSettings.separateOutput, monitorChoice).fallback)
            return false;
        reference = referenceFor(state.master);
        if (!reference) return !listen;
        monitorReferenceSuspended = listen;
    }
    const auto current = reference->referenceListening();
    if (!current || (*current != listen && !reference->setPatchParameter("listen", listen ? 1.f : 0.f))) return false;
    const std::scoped_lock lock(mutex);
    const auto route = resolveMonitorRoute(state, hardwareOutputs, monitorDeviceChannels, clickSettings.separateOutput, monitorChoice);
    monitorReferenceSuspended = route.fallback || reference != referenceFor(state.master);
    return !listen || !monitorReferenceSuspended;
}

void Session::applyMonitorOutput(float* const* outputs, int channels, int frames, bool allowReference)
{
    if (looperOnly || frames <= 0) return;
    const auto activeChannels = std::min(channels, monitorDeviceChannels);
    auto route = resolveMonitorRoute(state, hardwareOutputs, activeChannels, clickSettings.separateOutput, monitorChoice);
    if (route.output != route.source &&
        (!outputs[route.output] || !outputs[route.output + 1] || !outputs[route.source] || !outputs[route.source + 1]))
    {
        route = resolveMonitorRoute(state, hardwareOutputs, activeChannels, clickSettings.separateOutput, {});
        route.fallback = true;
    }
    const bool newlySuspended = route.fallback && !monitorReferenceSuspended;
    monitorReferenceSuspended |= route.fallback;
    const auto previous = std::exchange(previousMonitorOutput, route.output);
    if (route.output < 0) return;
    if (previous >= 0 && (previous != route.output || newlySuspended))
        monitorGain.setCurrentAndTargetValue(0.f);

    if (route.output != route.source)
        for (int lane = 0; lane < 2; ++lane)
        {
            auto* source = outputs[route.source + lane];
            auto* destination = outputs[route.output + lane];
            if (source && destination)
            {
                juce::FloatVectorOperations::copy(destination, source, frames);
                juce::FloatVectorOperations::clear(source, frames);
            }
        }
    auto* left = outputs[route.output];
    auto* right = route.stereo ? outputs[route.output + 1] : nullptr;
    if (left && right)
        if (const auto reference = referenceFor(state.master))
            reference->processReferenceMonitor(left, right, frames, deviceRate, allowReference &&
                                               !route.fallback && !monitorReferenceSuspended);

    monitorGain.setTargetValue(monitorControls.mute ? 0.f : monitorControls.dim ? studio::monitorDimGain : 1.f);
    monitorMono.setTargetValue(monitorControls.mono ? 1.f : 0.f);
    if (!monitorGain.isSmoothing() && monitorGain.getCurrentValue() == 1.f &&
        !monitorMono.isSmoothing() && monitorMono.getCurrentValue() == 0.f)
        return;
    for (int sampleIndex = 0; sampleIndex < frames; ++sampleIndex)
    {
        const float gain = monitorGain.getNextValue();
        const float mono = monitorMono.getNextValue();
        if (left && right && mono != 0.f)
        {
            const float center = 0.5f * (left[sampleIndex] + right[sampleIndex]);
            left[sampleIndex] = std::lerp(left[sampleIndex], center, mono);
            right[sampleIndex] = std::lerp(right[sampleIndex], center, mono);
        }
        if (left) left[sampleIndex] *= gain;
        if (right) right[sampleIndex] *= gain;
    }
}
