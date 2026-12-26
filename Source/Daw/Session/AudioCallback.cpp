#include "../Session.h"
#include "../HardwareInsertEngine.h"
#include "../Mixer.h"
#include "../InternalRecording.h"
#include "../RateBridge.h"
#include "CaptureSpool.h"
#include "CaptureRateTransfer.h"
#include "SessionDetail.h"

using SessionDetail::toFrame;
using SessionDetail::outputWindow;

namespace
{
float atFraction(const float* samples, int count, double position)
{
    if (count == 0) return 0;
    position = std::clamp(position, 0.0, static_cast<double>(count - 1));
    const auto index = static_cast<int>(position);
    const auto next = std::min(count - 1, index + 1);
    return samples[index] + (samples[next] - samples[index]) * static_cast<float>(position - index);
}
}

// Supplies only the audible mixer blocks. Latency-compensation preroll must never consume input.
struct Session::LiveInputBlock final : MixerInput
{
    LiveInputBlock(Session& owner, const float* const* inputs, int channels)
        : session(owner), direct(inputs), directChannels(channels)
    {
        audible = std::any_of(session.monitoring.begin(), session.monitoring.end(),
                              [](const RecordRoute& route) { return route.monitorAudible && !route.midi; });
    }

    void read(Tracks& tracks, int offset, int frames) override
    {
        const auto decay = static_cast<float>(std::exp(-frames / (0.22 * session.rate)));
        for (size_t i = 0; i < session.monitorSources.size(); ++i)
        {
            const auto source = session.monitorSources[i];
            auto* buffer = session.monitorBuffer.getWritePointer(static_cast<int>(i));
            if (!source.input && direct && source.directAvailable(directChannels, session.playbackGeneration()) && direct[source.channel])
                std::copy_n(direct[source.channel] + deviceOffset + offset, frames, buffer);
            else if (!source.input)
                juce::FloatVectorOperations::clear(buffer, frames);
            else
                readQueued(source, buffer, frames, offset);
            const auto range = juce::FloatVectorOperations::findMinAndMax(buffer, frames);
            session.monitorPeaks[i] = juce::jmax(session.monitorPeaks[i] * decay,
                std::abs(range.getStart()), std::abs(range.getEnd()));
        }
        for (size_t i = 0; i < session.monitoring.size(); ++i)
        {
            const auto& route = session.monitoring[i];
            if (route.midi || !juce::isPositiveAndBelow(route.track, static_cast<int>(session.state.tracks.size())))
                continue;
            const auto channels = session.monitorChannels[i];
            const auto* left = session.monitorBuffer.getReadPointer(channels[0]);
            const auto* right = session.monitorBuffer.getReadPointer(channels[1]);
            if (i < session.recentAudio.size() && session.recentAudioClock && session.takes.empty())
            {
                auto& history = session.recentAudio[i];
                if (history.track == session.state.tracks[static_cast<size_t>(route.track)].id)
                {
                    if (route.available(directChannels, session.playbackGeneration()))
                    {
                        const auto clock = *session.recentAudioClock;
                        const auto at = clock.position + (clock.moving ? offset - clock.offset : 0);
                        const auto conversionDelay = session.rate == session.deviceRate ? 0.0 :
                            session.deviceBridge->deviceInputLatency() / session.deviceRate;
                        const auto captureDelay = route.input ? route.input->delaySeconds() : session.deviceInputDelay + conversionDelay;
                        const auto delay = toFrame(captureDelay + session.deviceOutputDelay +
                            session.state.tracks[static_cast<size_t>(route.track)].recordingOffset, session.rate);
                        history.append(left, right, frames, at, clock.moving, delay);
                    }
                    else history.clear();
                }
            }
            if (route.track == session.monitoredTunerTrack)
                session.inputPitch.append(left, frames);
            if (route.monitorAudible)
                tracks[static_cast<size_t>(route.track)] = {left, right};
        }
    }

    void readQueued(CaptureLane source, float* buffer, int frames, int offset)
    {
        const float* recorded = nullptr;
        const auto first = takeStart >= 0 ? session.recordingFrame(takeStart) : 0;
        if (takeStart >= 0)
            for (const auto& take : session.takes)
                if (const auto lane = take.route.findLane(source); lane >= 0)
                {
                    recorded = take.samples[lane].data() + (take.spool ? 0 : first);
                    break;
                }
        if (recorded && session.captureRate == session.rate)
            std::copy_n(recorded + offset, frames, buffer);
        else if (recorded)
        {
            const auto length = session.recordingFrame(takeStart + takeLength) - first;
            for (int j = 0; j < frames; ++j)
                buffer[j] = atFraction(recorded, length,
                    (takeStart + offset + j) * session.captureRate / session.rate - first);
        }
        else
            source.input->read(buffer, frames, session.rate);
    }

    Session& session;
    const float* const* direct;
    int directChannels;
    int deviceOffset = 0, takeStart = -1, takeLength = 0;
};

void Session::queueContendedCapture(const float* const* inputs, int channels, int frames, double time)
{
    const auto epoch = captureEpoch.load(std::memory_order_acquire);
    if (!captureClockActive.load(std::memory_order_acquire) || epoch != captureEpoch.load(std::memory_order_acquire))
        return;
    auto& pending = *contendedCapture;
    if (pending.epoch != epoch)
    {
        pending.epoch = epoch;
        pending.beforeStop.clear();
        pending.afterStop.clear();
    }
    const auto stopping = (captureRecoveryState.fetch_or(recoveryPending, std::memory_order_acq_rel) & recoveryStopping) != 0;
    auto& queue = stopping ? pending.afterStop : pending.beforeStop;
    // Keep the earliest blocks, including the first block of latency tail after Stop.
    // Any frames we cannot buffer form a single gap after those blocks.
    const auto& input = queue.blocks.front().input;
    if (queue.missed != 0 || queue.size == queue.blocks.size() ||
        frames > input.getNumSamples() || channels > input.getNumChannels())
    {
        queue.missed += frames;
        return;
    }
    auto& block = queue.blocks[queue.size++];
    for (int channel = 0; channel < channels; ++channel)
        if (inputs && inputs[channel]) block.input.copyFrom(channel, 0, inputs[channel], frames);
        else block.input.clear(channel, 0, frames);
    block.time = time;
    block.channels = channels;
    block.frames = frames;
}

void Session::audioDeviceIOCallbackWithContext(const float* const* inputs, int inputChannels, float* const* outputs,
                                               int channels, int count,
                                               const juce::AudioIODeviceCallbackContext&)
{
    const auto knownChannels = std::min(channels, static_cast<int>(lastDeviceOutput->size()));
    const auto isHardwareSend = [](int channel, int pair) {
        return pair >= 0 && (channel == pair || channel == pair + 1);
    };
    constexpr auto fadeSeconds = 0.005;
    const std::unique_lock guard(mutex, std::try_to_lock);
    if (!guard.owns_lock())
    {
        callbackConflicts.fetch_add(1, std::memory_order_relaxed);
        const auto send = hardwareInsert->packedSend.load(std::memory_order_relaxed);
        if (send >= 0) hardwareInsert->interrupted.store(true, std::memory_order_relaxed);
        if (captureClockActive.load(std::memory_order_acquire))
            queueContendedCapture(inputs, inputChannels, count, juce::Time::getMillisecondCounterHiRes() * 0.001);
        // Only the audio thread touches the continuity state. Preserve the edge of
        // the last output and fade it away while the engine is unavailable.
        const auto step = static_cast<float>(1.0 / (fadeSeconds * deviceRate));
        for (int frame = 0; frame < count; ++frame)
        {
            for (int channel = 0; channel < knownChannels; ++channel)
                if (outputs[channel]) outputs[channel][frame] = isHardwareSend(channel, send) ? 0.f :
                    (*lastDeviceOutput)[static_cast<size_t>(channel)] * interruptedOutputGain;
            interruptedOutputGain = std::max(0.0f, interruptedOutputGain - step);
        }
        for (int channel = knownChannels; channel < channels; ++channel)
            if (outputs[channel]) juce::FloatVectorOperations::clear(outputs[channel], count);
        outputInterrupted = count > 0 || outputInterrupted;
        return;
    }
    const auto callbackTime = capturing ? juce::Time::getMillisecondCounterHiRes() * 0.001 : 0.0;
    midiCaptureClock.reset();
    const auto updateViews = juce::ScopeGuard{[this, count] {
        publishPosition();
        publishMeterLevels();
        publishTrackSpectra(count);
    }};
    const auto preserveOutputEdge = juce::ScopeGuard{[&] {
        if (count <= 0) return;
        const auto send = hardwareInsert->packedSend.load(std::memory_order_relaxed);
        if (outputInterrupted)
        {
            const auto fade = std::clamp(juce::roundToInt(deviceRate * fadeSeconds), 1, count);
            for (int channel = 0; channel < knownChannels; ++channel)
                if (auto* out = outputs[channel]; out && !isHardwareSend(channel, send))
                {
                    const auto held = (*lastDeviceOutput)[static_cast<size_t>(channel)] * interruptedOutputGain;
                    for (int frame = 0; frame < fade; ++frame)
                        out[frame] = std::lerp(held, out[frame], static_cast<float>(frame + 1) / fade);
                }
            outputInterrupted = false;
            interruptedOutputGain = 1;
        }
        for (int channel = 0; channel < knownChannels; ++channel)
            (*lastDeviceOutput)[static_cast<size_t>(channel)] = outputs[channel] && !isHardwareSend(channel, send) ? outputs[channel][count - 1] : 0.0f;
    }};
    const auto applyDeviceVolume = juce::ScopeGuard{[&] {
        deviceGain.setTargetValue(outputGain.load());
        if (!deviceGain.isSmoothing() && deviceGain.getCurrentValue() == 1.0f)
            return;
        const auto send = hardwareInsert->packedSend.load(std::memory_order_relaxed);
        for (int i = 0; i < count; ++i)
        {
            const auto gain = deviceGain.getNextValue();
            for (int ch = 0; ch < channels; ++ch)
                if (outputs[ch] && !isHardwareSend(ch, send)) outputs[ch][i] *= gain;
        }
    }};
    const auto spectrumTap = juce::ScopeGuard{[&] {
        if (!spectrumEnabled) return;
        const auto peaks = spectrum.append(outputs, channels, count);
        for (size_t channel = 0; channel < peaks.size(); ++channel)
        {
            auto& maximum = masterIntervalPeaks[channel];
            auto value = maximum.load(std::memory_order_relaxed);
            while (peaks[channel] > value && !maximum.compare_exchange_weak(value, peaks[channel], std::memory_order_relaxed)) {}
        }
        spectrumFrames += count;
        if (spectrumFrames < deviceRate / 30.0) return;
        const std::unique_lock reader(spectrumReadMutex, std::try_to_lock);
        if (reader.owns_lock())
        {
            *publishedSpectrum = spectrum.snapshot(deviceRate);
            spectrumFrames = 0;
        }
    }};
    auto& pending = *contendedCapture;
    const auto stopAfterRecovery = std::exchange(stopAfterCaptureRecovery, false);
    if (capturing && pending.epoch == captureEpoch.load(std::memory_order_relaxed))
    {
        const auto replay = [&](const ContendedQueue& queue) {
            for (size_t i = 0; capturing && i < queue.size; ++i)
            {
                const auto& block = queue.blocks[i];
                processDeviceBlock(block.input.getArrayOfReadPointers(), block.channels,
                                   pending.discardedOutput.getArrayOfWritePointers(),
                                   pending.discardedOutput.getNumChannels(), block.frames, block.time);
            }
            if (capturing) missedCaptureFrames += queue.missed;
        };
        replay(pending.beforeStop);
        if (stopAfterRecovery)
        {
            if (capturing && pending.beforeStop.missed > 0)
                processWorking(nullptr, 0, pending.discardedOutput.getArrayOfWritePointers(),
                               pending.discardedOutput.getNumChannels(), 0, callbackTime);
            setRecordingStopFrame();
        }
        replay(pending.afterStop);
    }
    else if (stopAfterRecovery) setRecordingStopFrame();
    pending.beforeStop.clear();
    pending.afterStop.clear();
    if (hardwareInsert->interrupted.exchange(false, std::memory_order_relaxed))
        resetHardwareInsert(studio::HardwareFault::callback);
    const bool allowReference = playing && !capturing;
    const bool hardware = beginHardwareInsertBlock(inputs, inputChannels, outputs, channels, count);
    processDeviceBlock(inputs, inputChannels, outputs, channels, count, callbackTime);
    if (hardware) finishHardwareInsertBlock(count);
    applyMonitorOutput(outputs, channels, count, allowReference);
    processHardwareProbe(inputs, inputChannels, outputs, channels, count);
    captureRecoveryState.store(capturing && requestedStop >= 0 ? recoveryStopping : 0, std::memory_order_relaxed);
}

void Session::processDeviceBlock(const float* const* inputs, int inputChannels, float* const* outputs,
                                 int channels, int count, double callbackTime)
{
    ++captureReadBatch;
    const auto beginReads = [this, seconds = count / deviceRate](const RecordRoute& route) {
        for (int lane = 0; lane < route.sourceChannels(); ++lane)
            if (auto* input = route.lane(lane).input)
                input->beginReadBatch(captureReadBatch, seconds);
    };
    if (capturing)
        for (const auto& take : takes)
            beginReads(take.route);
    for (const auto& route : monitoring)
        beginReads(route);
    if (deviceRate == rate)
    {
        processWorking(inputs, inputChannels, outputs, channels, count, callbackTime);
        return;
    }
    const auto outputChannels = std::min(channels, deviceOutputChannels);
    for (int offset = 0; offset < count; offset += RateBridge::blockSize)
    {
        const auto size = std::min(RateBridge::blockSize, count - offset);
        auto destination = outputWindow<OutputControl::maxChannels>(outputs, outputChannels, offset);
        deviceBridge->process(destination.data(), size, [&](juce::AudioBuffer<float>& buffer, int workingFrames) {
            const auto directChannels = std::min(inputChannels, bridgedInputs.getNumChannels());
            deviceBridge->convertDeviceInputs(inputs, directChannels, offset, size, workingFrames,
                                              bridgedInputs, bridgedInputPointers.data());
            if (workingFrames == 0) return;
            buffer.clear(0, workingFrames);
            processWorking(bridgedInputPointers.data(), directChannels, buffer.getArrayOfWritePointers(), outputChannels,
                           workingFrames, callbackTime + offset / deviceRate);
        }, true);
    }
    for (int channel = outputChannels; channel < channels; ++channel)
        if (outputs[channel]) juce::FloatVectorOperations::clear(outputs[channel], count);
}

void Session::flushCaptureRateTail(Take& take)
{
    const auto* transfer = take.rateTransfer.get();
    if (!transfer || transfer->pendingFrames() == 0) return;
    const auto audio = transfer->pending();
    const auto frames = transfer->pendingFrames();
    const auto offset = transfer->pendingStart();
    if (transfer->dryOnly)
    {
        if (take.drySpool && !take.dryOmitted)
            take.drySpool->pushFrames(audio.data(), frames);
    }
    else
    {
        if (take.spool)
            take.spool->pushFrames(audio.data(), frames);
        else
            for (int lane = 0; lane < take.route.channels(); ++lane)
                std::copy_n(audio[lane], frames, take.samples[lane].data() + offset);
        if (autoLoopPasses > 0)
            copyAutoLoopSamples(take, offset, frames, false, audio.data());
    }
    take.rateTransfer->clearTail();
}

void Session::writeCaptureRateBlock(Take& take, int recordingStart, int frames, int workingEnd)
{
    auto& transfer = *take.rateTransfer;
    if (transfer.dryOnly && take.drySpool && !take.dryOmitted &&
        !take.drySpool->canWrite(frames + transfer.pendingFrames()))
        take.dryOmitted = true;
    flushCaptureRateTail(take);
    if (frames == 0) return;

    const auto storage = take.spool ? 0 : recordingStart;
    studio::CaptureRateTransfer::Audio audio {};
    for (int lane = 0; lane < take.route.channels(); ++lane)
        audio[lane] = take.samples[lane].data() + storage;
    const auto ready = transfer.stage(audio, take.route.channels(), frames, recordingStart, workingEnd, rate / captureRate);
    if (ready == 0) return;
    if (transfer.dryOnly)
    {
        if (take.drySpool && !take.dryOmitted) take.drySpool->pushFrames(audio.data(), ready);
    }
    else
    {
        if (take.spool) take.spool->pushFrames(audio.data(), ready);
        if (autoLoopPasses > 0) copyAutoLoopSamples(take, recordingStart, ready, false, audio.data());
    }
}

void Session::processWorking(const float* const* inputs, int inputChannels, float* const* outputs, int channels,
                             int count, double callbackTime)
{
    recentAudioClock.reset();
    if (looperOnly)
    {
        const auto release = static_cast<float>(std::exp(-count / (0.22 * rate)));
        for (auto& peak : looperBusPeaks) peak *= release;
    }
    mixer->setLowLatencyRouting(lowLatencyRouting());
    LiveInputBlock block(*this, inputs, inputChannels);
    MixerInput* live = monitoring.empty() ? nullptr : &block;
    const auto hearLooperInput = !looperOnly || state.tracks.empty() || state.tracks.front().monitor;
    if (!playing)
    {
        recentAudioClock = RecentAudioClock{frame};
        if (live || std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) { return track.isMidi; }))
            mixer->render(state, outputs, channels, count, frame, false, live);
        else
        {
            mixer->idle(count);
            Mixer::silence(outputs, channels, count);
        }
        if (!hearLooperInput) Mixer::silence(outputs, channels, count);
        renderAudioPreview(outputs, channels, count);
        renderAutoLooperPlayback(outputs, channels, count);
        return;
    }
    if (capturing)
    {
        clearRecentAudio();
        Mixer::silence(outputs, channels, count);
        const auto endCapture = [this](RecordingEnd reason) {
            recordingReport.end = reason;
            captureClockActive.store(false, std::memory_order_relaxed);
            playing = capturing = false;
        };
        if (std::any_of(takes.begin(), takes.end(), [this](const Take& take) {
                return !take.route.available(directInputChannels, playbackGeneration());
            }))
        {
            endCapture(RecordingEnd::deviceLost);
            return;
        }
        auto capacity = captureCapacity;
        if (requestedStop >= 0)
        {
            int64_t required = 0;
            for (const auto& take : takes)
                if (take.aligned)
                    required = std::max(required, requestedStop - take.start);
            capacity = static_cast<int>(juce::jlimit<int64_t>(captured, capacity, required));
        }
        const auto exactMissed = std::exchange(missedCaptureFrames, 0) * rate / deviceRate + missedDeviceFraction;
        auto missed = static_cast<int>(exactMissed);
        missedDeviceFraction = exactMissed - missed;
        const auto missedPreroll = static_cast<int>(std::min<int64_t>(missed, countInRemaining));
        countInRemaining -= missedPreroll;
        missed -= missedPreroll;
        const auto lead = static_cast<int>(std::min<int64_t>(count, countInRemaining));
        if (lead > 0)
        {
            const auto outputChannels = std::min(channels, OutputControl::maxChannels);
            if (captureRange.valid())
            {
                const auto first = std::max<int64_t>(0, captureStart - countInRemaining);
                const auto silence = static_cast<int>(std::min<int64_t>(lead, std::max<int64_t>(0, countInRemaining - captureStart)));
                if (live && silence > 0)
                    mixer->render(state, outputs, outputChannels, silence, frame, false, live, 0, nullptr, true);
                if (silence < lead)
                {
                    if (first >= nextBackingLookAhead)
                        prefetchRecordBacking(outputChannels, first, first, lead - silence);
                    auto backing = outputWindow<OutputControl::maxChannels>(outputs, channels, silence);
                    mixer->render(state, backing.data(), outputChannels, lead - silence, first, true, live, silence);
                }
            }
            else if (live)
                mixer->render(state, outputs, outputChannels, lead, frame, false, live, 0, nullptr, true);
            if (!hearLooperInput) Mixer::silence(outputs, channels, lead);
            renderClick(outputs, channels, lead, countInLength - countInRemaining, true, 0, countInTempo);
            for (size_t i = 0; i < takes.size(); ++i)
                for (int lane = 0; lane < takes[i].route.sourceChannels(); ++lane)
                {
                    const auto source = takes[i].route.lane(lane);
                    if (!source.input ||
                        std::any_of(takes.begin(), takes.begin() + i, [&](const Take& other) { return other.route.findLane(source) >= 0; }) ||
                        std::any_of(monitoring.begin(), monitoring.end(), [&](const RecordRoute& route) { return route.findLane(source) >= 0; }))
                        continue;
                    float discarded[512];
                    for (int offset = 0; offset < lead; offset += 512)
                        source.input->read(discarded, std::min(512, lead - offset), rate);
                }
            countInRemaining -= lead;
            if (lead == count)
                return;
        }
        const auto missing = std::min(missed, capacity - captured);
        const auto missingStart = recordingFrame(captured);
        const auto missingSize = recordingFrame(captured + missing) - missingStart;
        const auto diskReady = [&](int frames) {
            return std::all_of(takes.begin(), takes.end(), [frames](const Take& take) {
                const auto* transfer = take.rateTransfer.get();
                const auto staged = transfer && !transfer->dryOnly ? transfer->pendingFrames() : 0;
                return !take.spool || take.spool->canWrite(frames + staged);
            });
        };
        const auto pushDry = [](Take& take, const std::array<std::vector<float>, 2>* audio, int frames) {
            if (!take.drySpool || take.dryOmitted) return;
            if (take.drySpool->canWrite(frames))
                take.drySpool->push(audio, frames);
            else
                take.dryOmitted = true;
        };
        if (!diskReady(missingSize))
        {
            endCapture(RecordingEnd::diskSlow);
            return;
        }
        for (auto& take : takes)
        {
            if (take.route.isInternal())
            {
                if (requestedStop >= 0) continue;
                take.internalFrames = captured + missing;
            }
            if (missing > 0 && take.rateTransfer)
            {
                flushCaptureRateTail(take);
                take.rateTransfer->clearHistory();
            }
            pushDry(take, nullptr, missingSize);
            if (take.spool)
                take.spool->push(nullptr, missingSize);
            else
                for (int lane = 0; lane < take.route.channels(); ++lane)
                    std::fill_n(take.samples[lane].data() + missingStart, missingSize, 0.0f);
        }
        recordingReport.missingFrames += missing;
        captured += missing;
        if (requestedStop < 0 && missing > 0)
        {
            const auto previousOffset = backingOffset;
            backingOffset += missing;
            if (captureRange.valid() && autoLoopPasses == 0)
            {
                if (backingOffset >= captureEnd)
                    requestedStop = captureEnd;
                const auto passEnd = toFrame(captureRange.end, rate);
                const auto passLength = passEnd - captureStart;
                if (recordPasses && (previousOffset - captureStart) / passLength != (backingOffset - captureStart) / passLength)
                {
                    mixer->reset(true);
                    resetPluginsAtBoundary();
                }
                frame = recordPasses && backingOffset < captureEnd ?
                    captureStart + (backingOffset - captureStart) % passLength :
                    std::min(passEnd, backingOffset);
            }
            else
            {
                if (looperOnly && autoLoopPasses > 0 && !continuingLooper && looperOptions.stopMetronome &&
                    frame < toFrame(captureRange.end, rate) && frame + missing >= toFrame(captureRange.end, rate))
                    looperClickSuppressed = click;
                frame += missing;
                if (autoLoopPasses > 0 && backingOffset >= captureEnd) requestedStop = captureEnd;
            }
        }
        const int size = std::min(count - lead, capacity - captured);
        if (size > 0 && requestedStop < 0 && !midiCaptureClock)
            midiCaptureClock = MidiCaptureClock{callbackTime + lead / rate, backingOffset - captureStart};
        const auto sampleOffset = recordingFrame(captured);
        const auto framesToRecord = recordingFrame(captured + size) - sampleOffset;
        if (!diskReady(framesToRecord))
        {
            endCapture(RecordingEnd::diskSlow);
            return;
        }
        const auto printEffects = looperOnly && autoLoopPasses > 0;
        const auto alignTake = [&](Take& take, int effectLatency) {
            if (take.aligned) return;
            const auto* input = take.route.input.get();
            const auto latency = input ? toFrame(input->delaySeconds(), rate) + outputLatency + lead : inputLatency;
            take.start = (captureRange.valid() ? captureStart : frame - missing) - latency - effectLatency;
            take.printedLatency = effectLatency;
            take.aligned = true;
        };
        for (size_t i = 0; i < takes.size(); ++i)
        {
            auto& take = takes[i];
            if (take.route.midi || take.route.isInternal())
                continue;
            const auto& route = take.route;
            for (int lane = 0; lane < route.channels(); ++lane)
            {
                auto* destination = take.samples[lane].data() + (take.spool ? 0 : sampleOffset);
                const auto source = route.lane(lane);
                if (take.rateTransfer && !source.input && size > 0)
                {
                    const auto* direct = inputs && juce::isPositiveAndBelow(source.channel, inputChannels)
                        ? inputs[source.channel] : nullptr;
                    take.rateTransfer->convert(lane, destination, framesToRecord, sampleOffset, captured, size,
                        rate / captureRate, [&](int frame) { return direct ? direct[lead + frame] : 0.f; });
                }
                else if (lane == 1 && route.duplicateInput)
                    std::copy_n(take.samples[0].data() + (take.spool ? 0 : sampleOffset), framesToRecord, destination);
                else if (source.input)
                {
                    auto prior = takes.begin();
                    int priorLane = -1;
                    for (; prior != takes.begin() + i; ++prior)
                        if ((priorLane = prior->route.findLane(source)) >= 0)
                            break;
                    if (priorLane < 0)
                    {
                        if (!source.input->readForTake(destination, framesToRecord, captureRate))
                        {
                            endCapture(RecordingEnd::deviceLost);
                            return;
                        }
                    }
                    else
                        std::copy_n(prior->samples[priorLane].data() + (prior->spool ? 0 : sampleOffset), framesToRecord, destination);
                }
                else if (inputs && juce::isPositiveAndBelow(source.channel, inputChannels) && inputs[source.channel])
                    std::copy_n(inputs[source.channel] + lead, size, destination);
                else
                    std::fill_n(destination, framesToRecord, 0.0f);
                auto& peak = take.peaks[lane];
                peak *= static_cast<float>(std::exp(-count / (0.22 * rate)));
                if (framesToRecord > 0)
                {
                    const auto range = juce::FloatVectorOperations::findMinAndMax(destination, framesToRecord);
                    peak = juce::jmax(peak, std::abs(range.getStart()), std::abs(range.getEnd()));
                }
            }
        }
        // Commit only once all lanes succeeded. Otherwise one spool could
        // contain a longer prefix than another after a split-input dropout.
        for (auto& take : takes)
        {
            if (take.route.midi || take.route.isInternal()) continue;
            if (!printEffects)
            {
                alignTake(take, 0);
                if (take.rateTransfer)
                {
                    if (size > 0) writeCaptureRateBlock(take, sampleOffset, framesToRecord, captured + size);
                }
                else
                {
                    if (autoLoopPasses > 0) copyAutoLoopSamples(take, sampleOffset, framesToRecord, false);
                    if (take.spool) take.spool->push(&take.samples, framesToRecord);
                }
            }
        }
        auto mixOutputs = outputWindow<OutputControl::maxChannels>(outputs, channels, lead);
        block.deviceOffset = lead;
        block.takeStart = captured;
        block.takeLength = size;
        if (printEffects && size > 0)
        {
            // Print the live strip before adding the click and the already recorded loop layers.
            auto& take = takes.front();
            float* wet[] {take.processed[0].data(), take.processed[1].data()};
            if (take.rateTransfer) writeCaptureRateBlock(take, sampleOffset, framesToRecord, captured + size);
            else pushDry(take, &take.samples, framesToRecord);
            mixer->render(state, wet, 2, size, frame, false, live, 0, nullptr, true, {}, true);
            if (!take.aligned)
                alignTake(take, mixer->renderedInputLatency(state, take.route.track));
            copyAutoLoopSamples(take, sampleOffset, size, true);
            take.spool->push(&take.processed, size);
            {
                const auto span = toFrame(captureRange.end, rate) - captureStart;
                const auto elapsed = backingOffset - captureStart;
                const auto initialEnd = continuingLooper ? 0 : span * autoLoopPasses;
                MonitorDestinations destinations;
                const auto targetCount = monitorDestinations(destinations, std::min(channels, OutputControl::maxChannels), true);
                auto layer = std::upper_bound(looperOverdubs.begin(), looperOverdubs.end(), elapsed,
                    [span](int64_t at, const AutoLooperOverdub& overdub) { return at < overdub.start + span; });
                for (int i = 0; i < size; ++i)
                {
                    const auto at = elapsed + i;
                    while (layer != looperOverdubs.end() && at >= layer->start + span) ++layer;
                    const auto recordingLayer = at < initialEnd || (layer != looperOverdubs.end() && at >= layer->start);
                    const auto bus = recordingLayer ? 0 : 1;
                    const auto gain = looperGains[bus];
                    const auto left = wet[0][i] * gain, right = wet[1][i] * gain;
                    if (recordingLayer || at >= initialEnd + performanceCountInFrames)
                        looperBusPeaks[bus] = std::max({looperBusPeaks[bus], std::abs(left), std::abs(right)});
                    if (!hearLooperInput) continue;
                    for (const auto& target : std::span(destinations).first(targetCount))
                    {
                        if (auto* output = mixOutputs[target.channel])
                            output[i] = channels == 1 ? (left * target.left + right * target.right) * .5f : left * target.left;
                        if (channels > 1)
                            if (auto* output = mixOutputs[target.channel + 1]) output[i] = right * target.right;
                    }
                }
            }
            if (requestedStop < 0)
                renderRecordBacking(mixOutputs.data(), std::min(channels, OutputControl::maxChannels), size, nullptr);
        }
        else if (requestedStop < 0)
        {
            const auto internal = std::any_of(takes.begin(), takes.end(), [](const Take& take) { return take.route.isInternal(); });
            if (internal && size > CaptureSpool::bufferFrames)
            {
                endCapture(RecordingEnd::capacity);
                return;
            }
            if (internal)
            {
                auto capture = internalCaptureBuffers();
                const auto firstFrame = backingOffset;
                const auto rendered = renderRecordBacking(mixOutputs.data(), std::min(channels, OutputControl::maxChannels),
                                                           size, live, &capture);
                finishInternalCapture(capture, rendered, firstFrame);
            }
            else
                renderRecordBacking(mixOutputs.data(), std::min(channels, OutputControl::maxChannels), size, live);
        }
        else if (live && size > 0)
            mixer->render(state, mixOutputs.data(), std::min(channels, OutputControl::maxChannels), size, frame, false, live);
        if (live && lead + size < count)
        {
            block.takeStart = -1;
            block.deviceOffset = lead + size;
            auto tail = outputWindow<OutputControl::maxChannels>(outputs, channels, block.deviceOffset);
            mixer->render(state, tail.data(), std::min(channels, OutputControl::maxChannels), count - block.deviceOffset, frame, false, live);
            if (!hearLooperInput) Mixer::silence(tail.data(), std::min(channels, OutputControl::maxChannels), count - block.deviceOffset);
        }
        captured += size;
        capturing = captured < capacity;
        if (!capturing && requestedStop < 0) recordingReport.end = RecordingEnd::capacity;
        captureClockActive.store(capturing, std::memory_order_relaxed);
        playing = capturing;
    }
    else
    {
        renderPlayback(outputs, channels, count, live);
        renderAudioPreview(outputs, channels, count);
        renderAutoLooperPlayback(outputs, channels, count);
    }
}
