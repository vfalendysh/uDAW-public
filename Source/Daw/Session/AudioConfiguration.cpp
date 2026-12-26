#include "../Session.h"
#include "../../Shared/Ui/UiLanguage.h"
#include "../HardwareInsertEngine.h"
#include "../Mixer.h"
#include "../PluginHost.h"
#include "../RateBridge.h"
#include "SessionDetail.h"

using SessionDetail::toFrame;

double Session::sampleRate() const { const std::scoped_lock guard(mutex); return rate; }
double Session::playbackDeviceRate() const { const std::scoped_lock guard(mutex); return deviceRate; }

LowLatencyRouting Session::lowLatencyRouting() const
{
    LowLatencyRouting routing;
    const auto budget = getMonitorDelayBudget();
    if (budget < 0) return routing;
    routing.budgetSamples = juce::roundToInt(rate * budget * 0.001);
    for (const auto& input : monitoring)
        if (input.monitorAudible && !input.midi &&
            juce::isPositiveAndBelow(input.track, static_cast<int>(state.tracks.size())) &&
            input.available(directInputChannels, playbackGeneration()))
            routing.monitored.set(static_cast<size_t>(input.track));
    for (size_t i = 0; i < state.tracks.size(); ++i)
        if (midiMonitorTracks.contains(state.tracks[i].id))
            routing.monitored.set(i);
    return routing;
}

juce::StringArray Session::bypassedMonitorInserts() const
{
    if (getMonitorDelayBudget() < 0) return {};
    const std::scoped_lock guard(mutex);
    const auto align = playing || std::none_of(monitoring.begin(), monitoring.end(), [this](const auto& input) {
        return input.monitorAudible && !input.midi && input.available(directInputChannels, playbackGeneration());
    });
    return Mixer::bypassedMonitorInserts(state, align, lowLatencyRouting());
}

std::optional<Session::SignalInspection> Session::inspectSignalPath() const
{
    const std::unique_lock guard(mutex, std::try_to_lock);
    if (!guard.owns_lock()) return {};
    SignalInspection result;
    result.project.tracks = state.tracks;
    result.project.master = state.master;
    result.project.clips = state.clips;
    result.project.midiClips = state.midiClips;
    result.auditionTrack = auditionTrack;
    result.auditionLane = auditionLane;
    result.workingRate = juce::roundToInt(rate);
    result.playbackRate = juce::roundToInt(deviceRate);
    result.recordingRate = projectRates.recording;
    const auto availableMonitor = [&](const RecordRoute& route) {
        return route.monitorAudible && !route.midi && route.available(directInputChannels, playbackGeneration());
    };
    for (const auto& route : monitoring)
        if (availableMonitor(route) && juce::isPositiveAndBelow(route.track, static_cast<int>(state.tracks.size())))
            result.monitors.set(static_cast<size_t>(route.track));
    if (capturing)
        for (const auto& take : takes)
            if (juce::isPositiveAndBelow(take.route.track, static_cast<int>(state.tracks.size())))
                result.recordings.set(static_cast<size_t>(take.route.track));
    result.lowLatency = lowLatencyRouting();
    result.align = playing || !result.monitors.any();
    return result;
}

std::optional<Session::MonitorLatency> Session::monitorLatency(int track) const
{
    const std::scoped_lock guard(mutex);
    const auto route = std::find_if(monitoring.begin(), monitoring.end(), [track](const RecordRoute& input) {
        return input.track == track && input.monitorAudible && !input.midi;
    });
    if (route == monitoring.end() || !juce::isPositiveAndBelow(track, static_cast<int>(state.tracks.size())) ||
        !route->available(directInputChannels, playbackGeneration()))
        return {};
    const auto [inserts, compensation] = Mixer::monitorLatency(state, track, playing, lowLatencyRouting());
    const auto captureDelay = [&](int lane) {
        const auto* input = route->lane(lane).input;
        const auto conversionDelay = rate == deviceRate ? 0.0 : deviceBridge->deviceInputLatency() / deviceRate;
        return input ? input->delaySeconds() : deviceInputDelay + conversionDelay;
    };
    const auto inputDelay = route->stereo ? std::max(captureDelay(0), captureDelay(1)) : captureDelay(0);
    return MonitorLatency {inputDelay, inserts / rate, compensation / rate, outputLatency / rate, route->directStream != 0};
}
ProjectAudioRates Session::audioRates() const { const std::scoped_lock guard(mutex); return projectRates; }

bool Session::setAudioRates(ProjectAudioRates selected)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !selected.isValid() || projectRates == selected)
        return false;
    projectRates = selected;
    ++settingsRevision;
    setWorkingRate(selected.working);
    return true;
}

void Session::setWorkingRate(int working)
{
    if (rate != working)
    {
        recentAudio.clear();
        resetScenePlayback();
        sceneCapturing = false;
        stopLauncherCapture();
        const auto position = frame / rate;
        previewSource.reset();
        rate = working;
        frame = toFrame(position, rate);
        publishPosition();
        configureDeviceBridge();
        resetMixer();
    }
}

void Session::configureDeviceBridge()
{
    deviceBridge->prepare(rate, deviceRate, deviceOutputChannels);
    deviceBridge->prepareDeviceInputs(directInputChannels, deviceRate, rate);
    bridgedInputs.setSize(directInputChannels, deviceBridge->inputCapacity());
    bridgedInputPointers.resize(static_cast<size_t>(directInputChannels));
    const auto bridgeDelay = rate == deviceRate ? 0.0 : deviceBridge->latency() / deviceRate;
    outputLatency = static_cast<int>(toFrame(deviceOutputDelay + bridgeDelay, rate));
    const auto inputBridgeDelay = rate == deviceRate ? 0.0 : deviceBridge->deviceInputLatency() / deviceRate;
    inputLatency = outputLatency + static_cast<int>(toFrame(deviceInputDelay + inputBridgeDelay, rate));
    missedDeviceFraction = 0;
}

juce::String Session::refreshPluginTails() const
{
    juce::StringArray invalid, failed, notices;
    std::vector<std::shared_ptr<PluginRuntime>> pending;
    {
        const std::scoped_lock guard(mutex);
        if (mixer->takeMidiOverload()) notices.add(studio::tr("Live MIDI input exceeded the pending event limit."));
        const auto collect = [&](const PluginSlot& slot) {
            if (slot.live && slot.live->takeProcessingFailure()) failed.add(slot.name);
            if (slot.live && slot.live->takeInvalidAudio()) invalid.add(slot.name);
            if (slot.live && slot.live->needsTailRefresh()) pending.push_back(slot.live);
        };
        for (const auto& track : state.tracks)
        {
            if (track.instrument) collect(*track.instrument);
            for (const auto& slot : track.plugins) collect(slot);
        }
        for (const auto& slot : state.master.plugins) collect(slot);
    }
    for (const auto& runtime : pending) runtime->refreshTail();
    if (!invalid.isEmpty()) notices.add(studio::trf("Invalid audio muted from {0}.", {invalid.joinIntoString(", ")}));
    if (!failed.isEmpty()) notices.add(studio::trf("Processing failed. Reload the disabled plug-in {0}.", {failed.joinIntoString(", ")}));
    return notices.joinIntoString(" ");
}

uint64_t Session::pluginChanges() const
{
    const std::scoped_lock guard(mutex);
    uint64_t result = 0;
    const auto count = [&](const Track& track) {
        if (track.instrument && track.instrument->live)
            result += track.instrument->live->changes();
        for (const auto& slot : track.plugins)
            if (slot.live)
                result += slot.live->changes();
    };
    for (const auto& track : state.tracks)
        count(track);
    count(state.master);
    return result;
}

void Session::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    const std::scoped_lock guard(mutex);
    clearRecentAudio();
    callbackConflicts.store(0, std::memory_order_relaxed);
    lastDeviceOutput->fill(0);
    interruptedOutputGain = 1;
    outputInterrupted = false;
    const auto actual = device->getCurrentSampleRate();
    deviceRate = std::isfinite(actual) && actual > 0 ? actual : rate;
    deviceGain.reset(deviceRate, 0.005);
    deviceGain.setCurrentAndTargetValue(outputGain.load());
    monitorGain.reset(deviceRate, 0.005);
    monitorMono.reset(deviceRate, 0.005);
    monitorGain.setCurrentAndTargetValue(monitorControls.mute ? 0.f : monitorControls.dim ? studio::monitorDimGain : 1.f);
    monitorMono.setCurrentAndTargetValue(monitorControls.mono ? 1.f : 0.f);
    previousMonitorOutput = -1;
    resetHardwareInsert();
    const auto activeInputs = device->getActiveInputChannels();
    directInputChannels = activeInputs.countNumberOfSetBits();
    hardwareInsert->inputChannels = std::min(OutputControl::maxChannels, directInputChannels);
    hardwareInsert->inputs.set(HardwareOutputLayout::key(*device), activeInputs);
    hardwareInsert->buffer = device->getCurrentBufferSizeSamples();
    const auto activeOutputs = device->getActiveOutputChannels();
    hardwareOutputs.set(HardwareOutputLayout::key(*device), activeOutputs);
    monitorDeviceChannels = std::min(OutputControl::maxChannels, activeOutputs.countNumberOfSetBits());
    monitorReferenceSuspended |= studio::resolveMonitorRoute(state, hardwareOutputs, monitorDeviceChannels,
                                                             clickSettings.separateOutput, monitorChoice).fallback;
    deviceOutputChannels = std::max(2, monitorDeviceChannels);
    const auto recoveryFrames = std::clamp(device->getCurrentBufferSizeSamples(), 512, 8192);
    for (auto* queue : {&contendedCapture->beforeStop, &contendedCapture->afterStop})
    {
        for (auto& block : queue->blocks) block.input.setSize(directInputChannels, recoveryFrames);
        queue->clear();
    }
    contendedCapture->discardedOutput.setSize(deviceOutputChannels, recoveryFrames);
    captureRecoveryState.store(0, std::memory_order_relaxed);
    deviceOutputDelay = std::max(0, device->getOutputLatencyInSamples()) / deviceRate;
    deviceInputDelay = std::max(0, device->getInputLatencyInSamples()) / deviceRate;
    configureDeviceBridge();
    resetMixer();
    ++deviceGeneration;
}

void Session::audioDeviceStopped()
{
    const std::scoped_lock guard(mutex);
    clearRecentAudio();
    {
        const std::scoped_lock reader(meterReadMutex);
        publishedMeters = {};
    }
    {
        const std::scoped_lock reader(spectrumReadMutex);
        *publishedSpectrum = {};
        spectrum.clear();
        resetMasterPeakHold();
        spectrumFrames = 0;
    }
    if (capturing)
    {
        recordingReport.end = RecordingEnd::deviceLost;
        // JUCE removes or serializes its callbacks before notifying us. The
        // queued block cannot run through capture once this device stops.
        const auto& pending = *contendedCapture;
        if (pending.epoch == captureEpoch.load(std::memory_order_relaxed))
        {
            const auto afterStop = pending.afterStop.pendingFrames();
            const auto dropped = int64_t(missedCaptureFrames) + pending.beforeStop.pendingFrames() +
                                 (requestedStop >= 0 ? afterStop : 0);
            const auto workingFrames = static_cast<int64_t>(dropped * rate / deviceRate + missedDeviceFraction);
            const auto capacity = int64_t(captureCapacity) - captured;
            auto remaining = capacity;
            const auto alignedFramesAt = [&](int64_t boundary) {
                int64_t required = 0;
                for (const auto& take : takes)
                    if (take.aligned) required = std::max(required, boundary - take.start);
                return required;
            };
            if (requestedStop >= 0)
                remaining = std::min(remaining, alignedFramesAt(requestedStop) - captured);
            else if (captureRange.valid())
                remaining = std::min(remaining, captureEnd - backingOffset);
            const auto missing = std::clamp<int64_t>(workingFrames - countInRemaining, 0, std::max<int64_t>(0, remaining));
            recordingReport.missingFrames += missing;
            if (stopAfterCaptureRecovery && countInRemaining <= workingFrames)
            {
                const auto tail = alignedFramesAt(captureRange.valid() ? backingOffset : frame) - captured;
                const auto lateFrames = static_cast<int64_t>(afterStop * rate / deviceRate);
                recordingReport.missingFrames += std::max<int64_t>(0, std::min({tail, capacity - missing, lateFrames}));
            }
        }
    }
    previewSource.reset();
    autoLooperPlaybackTime = -1;
    playing = false;
    capturing = false;
    countInRemaining = 0;
    publishPosition();
    captureClockActive.store(false, std::memory_order_relaxed);
    directInputChannels = 0;
    monitorDeviceChannels = 0;
    hardwareInsert->inputChannels = 0;
    resetHardwareInsert(studio::HardwareFault::device);
    monitorReferenceSuspended |= monitorChoice.firstChannel >= 0;
    ++deviceGeneration;
}
