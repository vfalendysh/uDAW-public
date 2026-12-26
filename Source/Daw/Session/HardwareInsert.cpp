#include "../Session.h"
#include "../HardwareInsertEngine.h"
#include "../Mixer.h"
#include "../PluginHost.h"
#include "SessionDetail.h"

namespace
{
using namespace studio;

const HardwareProfile* calibration(const HardwareInsertSettings& choice, double rate, int buffer)
{
    const auto found = std::find_if(choice.profiles.begin(), choice.profiles.end(), [rate, buffer](const auto& item) {
        return item.matches(juce::roundToInt(rate), buffer);
    });
    return found == choice.profiles.end() ? nullptr : &*found;
}

bool targetAllowed(const Track& track)
{
    return !track.isGroup && !track.isMidi && !track.frozen && track.editLock == EditLock::none;
}

juce::String routeError(HardwareFault reason)
{
    switch (reason)
    {
        case HardwareFault::none: return {};
        case HardwareFault::device: return "Use two active stereo pairs on the same playback driver at the project working rate.";
        case HardwareFault::occupied: return "Use a spare send pair and a return with no recording or input monitoring.";
        case HardwareFault::capture: return "Stop recording, looping, scene playback and input monitoring before using hardware.";
        case HardwareFault::project: return "Choose an unlocked audio track with effects on and an audible signal path.";
        default: return "The hardware route is unavailable.";
    }
}
}

studio::HardwareFault Session::hardwareRouteStatus(const studio::HardwareInsertSettings& choice,
                                                   int& row, int& send, int& input) const
{
    using studio::HardwareFault;
    const auto target = std::find_if(state.tracks.begin(), state.tracks.end(),
        [&](const auto& track) { return track.id == choice.track; });
    if (target == state.tracks.end() || !targetAllowed(*target)) return HardwareFault::project;
    row = static_cast<int>(target - state.tracks.begin());
    const auto& engine = *hardwareInsert;
    if (deviceRate != rate || choice.device != hardwareOutputs.device || monitorDeviceChannels <= 0 ||
        engine.buffer < 1 || engine.buffer > 4096)
        return HardwareFault::device;
    send = hardwareOutputs.outputFor(choice.send, monitorDeviceChannels);
    input = engine.inputs.outputFor(choice.input, engine.inputChannels);
    if (send < 0 || input < 0) return HardwareFault::device;
    if (!studio::isSpareHardwareOutput(state, hardwareOutputs, monitorDeviceChannels, clickSettings.separateOutput,
                                      monitorChoice, choice.send))
        return HardwareFault::occupied;
    if (!takes.empty() || !monitoring.empty() || loop || punch || activeScene || queuedScene || hasLauncherPlayback() ||
        auditionTrack >= 0 || &playbackArrangement() != &state)
        return HardwareFault::capture;
    const auto anotherSolo = !target->mix.solo && std::any_of(state.tracks.begin(), state.tracks.end(),
        [](const auto& track) { return track.mix.solo; });
    if (target->mix.muted || anotherSolo || state.sidechainOnly.test(static_cast<size_t>(row)) ||
        !target->mix.effectsEnabled)
        return HardwareFault::project;
    return HardwareFault::none;
}

studio::HardwareInsertSnapshot Session::hardwareInsertSnapshot() const
{
    using namespace studio;
    const std::scoped_lock guard(mutex);
    const auto& engine = *hardwareInsert;
    HardwareInsertSnapshot result;
    result.settings = state.hardwareInsert;
    result.fault = engine.fault;
    result.rate = juce::roundToInt(deviceRate);
    result.buffer = engine.buffer;
    if (monitorDeviceChannels > 0 && engine.inputChannels > 0) result.device = hardwareOutputs.device;
    for (int first = 0; first < OutputControl::maxChannels; first += 2)
    {
        if (studio::isSpareHardwareOutput(state, hardwareOutputs, monitorDeviceChannels, clickSettings.separateOutput,
                                         monitorChoice, first))
            result.outputs.push_back(first);
        if (engine.inputs.outputFor(first, engine.inputChannels) >= 0) result.inputs.push_back(first);
    }
    if (result.settings.track.isNull()) return result;
    int row = -1, send = -1, input = -1;
    const auto availability = hardwareRouteStatus(result.settings, row, send, input);
    const auto* profile = calibration(result.settings, deviceRate, engine.buffer);
    if (profile) result.latency = profile->frames;
    if (engine.printReady) result.status = HardwareStatus::printReady;
    else if (availability != HardwareFault::none)
    {
        result.status = HardwareStatus::missing;
        result.fault = availability;
    }
    else if (engine.probing || engine.probeReady) result.status = HardwareStatus::calibrating;
    else if (engine.printing) result.status = HardwareStatus::printing;
    else if (engine.armed) result.status = HardwareStatus::armed;
    else if (engine.fault != HardwareFault::none) result.status = HardwareStatus::fault;
    else result.status = profile ? HardwareStatus::ready : HardwareStatus::unverified;
    return result;
}

juce::String Session::setHardwareInsert(studio::HardwareInsertSettings choice, uint64_t expectedRevision)
{
    const std::scoped_lock guard(mutex);
    if (state.revision != expectedRevision || playing || !takes.empty())
        return "Stop playback and reopen the hardware insert settings.";
    if (!choice.track.isNull())
    {
        const auto sameRoute = choice.device == state.hardwareInsert.device && choice.send == state.hardwareInsert.send &&
                               choice.input == state.hardwareInsert.input;
        choice.profiles = sameRoute ? state.hardwareInsert.profiles : std::vector<studio::HardwareProfile>{};
        int row = -1, send = -1, input = -1;
        const auto issue = hardwareRouteStatus(choice, row, send, input);
        const auto unchangedRoute = sameRoute && choice.track == state.hardwareInsert.track;
        if (issue != studio::HardwareFault::none && !(unchangedRoute && !choice.enabled))
            return routeError(issue);
    }
    if (!choice.valid()) return "The hardware insert settings are invalid.";
    if (choice != state.hardwareInsert)
    {
        checkpoint();
        state.hardwareInsert = std::move(choice);
    }
    resetHardwareInsert();
    return {};
}

juce::String Session::startHardwareCalibration()
{
    const auto snapshot = hardwareInsertSnapshot();
    auto probe = std::make_shared<studio::HardwareProbe>(studio::HardwareProfile{snapshot.rate, snapshot.buffer, 0});
    const std::scoped_lock guard(mutex);
    auto& engine = *hardwareInsert;
    if (playing || capturing || engine.probing || engine.printing)
        return "Stop playback and wait for the current hardware operation.";
    if (snapshot.settings != state.hardwareInsert || deviceRate != snapshot.rate || engine.buffer != snapshot.buffer)
        return "The device or route changed. Recheck the hardware pairs.";
    int row = -1, send = -1, input = -1;
    if (const auto issue = hardwareRouteStatus(state.hardwareInsert, row, send, input); issue != studio::HardwareFault::none)
        return routeError(issue);
    resetHardwareInsert();
    engine.probe = std::move(probe);
    engine.probing = true;
    engine.armedRevision = state.revision;
    engine.packedSend.store(send, std::memory_order_relaxed);
    return {};
}

juce::String Session::finishHardwareCalibration()
{
    std::shared_ptr<studio::HardwareProbe> probe;
    {
        const std::scoped_lock guard(mutex);
        if (!hardwareInsert->probeReady) return {};
        probe = hardwareInsert->probe;
    }
    const auto measured = probe->measure();
    const std::scoped_lock guard(mutex);
    auto& engine = *hardwareInsert;
    if (!engine.probeReady || engine.probe != probe || engine.armedRevision != state.revision)
        return "Calibration was cancelled or the project changed.";
    engine.probeReady = false;
    if (!measured)
    {
        engine.fault = studio::HardwareFault::signal;
        return "No clean, consistent stereo return. Check the routing before retrying.";
    }
    auto updated = state.hardwareInsert;
    auto& profiles = updated.profiles;
    std::erase_if(profiles, [&](const auto& item) { return item.matches(probe->profile.rate, probe->profile.buffer); });
    if (profiles.size() == studio::hardwareProfileLimit) profiles.erase(profiles.begin());
    profiles.push_back({probe->profile.rate, probe->profile.buffer, *measured});
    if (!updated.valid()) return "The measured delay is outside the compensation limit.";
    if (updated != state.hardwareInsert)
    {
        checkpoint();
        state.hardwareInsert = std::move(updated);
    }
    engine.fault = studio::HardwareFault::none;
    return {};
}

juce::String Session::armHardwareInsert()
{
    const std::scoped_lock guard(mutex);
    auto& engine = *hardwareInsert;
    if (playing || engine.probing || engine.probeReady || engine.printing)
        return "Stop playback and wait for calibration before arming hardware.";
    const auto& choice = state.hardwareInsert;
    if (!choice.enabled) return "Apply the settings with Use hardware insert switched on.";
    int row = -1, send = -1, input = -1;
    if (const auto issue = hardwareRouteStatus(choice, row, send, input); issue != studio::HardwareFault::none)
        return routeError(issue);
    const auto* profile = calibration(choice, deviceRate, engine.buffer);
    if (profile == nullptr) return "Calibrate this hardware route at the current rate and buffer size first.";
    if (PluginRuntime::chainLatency(state.tracks[static_cast<size_t>(row)]) + profile->frames > PluginRuntime::maxChainLatency)
        return "The insert chain plus the hardware delay exceeds the compensation limit.";
    resetHardwareInsert();
    engine.armed = true;
    engine.armedRevision = state.revision;
    engine.warm = profile->frames;
    engine.packedSend.store(send, std::memory_order_relaxed);
    mixer->reset();
    resetPlugins();
    return {};
}

void Session::resetHardwareInsert(studio::HardwareFault fault)
{
    auto& engine = *hardwareInsert;
    if (engine.printing && fault != studio::HardwareFault::none) playing = false;
    engine.armed = engine.probing = engine.probeReady = engine.printing = engine.printReady = false;
    engine.expectedFrame = -1;
    engine.warm = 0;
    engine.unansweredFrames = {};
    engine.sent = engine.returned = {};
    engine.fault = fault;
    engine.packedSend.store(-1, std::memory_order_relaxed);
    engine.interrupted.store(false, std::memory_order_relaxed);
}

void Session::cancelHardwareInsert()
{
    const std::scoped_lock guard(mutex);
    if (hardwareInsert->printing) playing = false;
    resetHardwareInsert();
}
