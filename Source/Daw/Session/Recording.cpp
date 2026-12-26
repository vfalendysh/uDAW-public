#include "../Session.h"
#include "../HardwareInsertEngine.h"
#include "../Mixer.h"
#include "../InternalRecording.h"
#include "../EditLockChecks.h"
#include "../PluginHost.h"
#include "../RateBridge.h"
#include "CaptureSpool.h"
#include "CaptureRateTransfer.h"
#include "SessionDetail.h"

#include <limits>
#include <new>
#include <set>

using SessionDetail::toFrame;
using SessionDetail::recordingLookAhead;
using SessionDetail::autoLooperContinuationFrames;

juce::String Session::record(int track)
{
    RecordRoute route{track, 0, {}};
    {
        const std::scoped_lock guard(mutex);
        if (juce::isPositiveAndBelow(track, state.tracks.size()))
        {
            const auto& destination = state.tracks[static_cast<size_t>(track)];
            if (destination.hasInternalInput())
            {
                route.internalSource = destination.internalInputSource;
                route.stereo = destination.stereoInput;
            }
        }
    }
    return record({route}, 0);
}

juce::String Session::record(const std::vector<RecordRoute>& routes, int countInBars, TimeRange overdubRange, bool asTake)
{
    return startRecording(routes, countInBars, overdubRange, 0, nullptr, nullptr, asTake);
}

juce::String Session::startRecording(const std::vector<RecordRoute>& routes, int countInBars, TimeRange overdubRange,
                                     int autoPasses, AutoLooperOverdub* resumeOverdub, AutoLooperMix* resumeMix, bool asTake) try
{
    const auto resumeLooper = resumeOverdub != nullptr;
    int length = 0, recordingLength = 0;
    bool canKeepOnDisk = false;
    double recordingRate = 0, workingRate = 0;
    TimeRange region;
    int64_t first = 0, last = 0;
    bool repeated = false;
    std::array<int, 64> previewLanes {}, internalRows {};
    internalRows.fill(-1);
    uint64_t revision = 0;
    uint64_t audioSettingsRevision = 0;
    const auto autoLooper = autoPasses > 0;
    const auto overdubbing = !autoLooper && overdubRange.valid();
    bool streamsBacking = false;
    const auto freeOnDisk = overdubbing ? -1 : juce::File::getSpecialLocation(juce::File::tempDirectory).getBytesFreeOnVolume();
    int64_t loopFrames = 0, performanceLead = 0;
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty())
            return "Finish the current take first.";
        if (hardwareInsert->armed || hardwareInsert->probing)
            return "Disarm the hardware insert before recording.";
        if (routes.empty())
            return "Arm at least one track.";
        std::set<int> armed;
        for (const auto& route : routes)
        {
            if (!juce::isPositiveAndBelow(route.track, static_cast<int>(state.tracks.size())) ||
                !armed.insert(route.track).second || !route.available(directInputChannels, playbackGeneration()))
                return "Every armed track needs an available input.";
            else if (const auto& track = state.tracks[static_cast<size_t>(route.track)];
                     track.frozen || track.isGroup || track.isMidi != route.midi ||
                     (route.midi && track.midiInput.isEmpty() && !track.hasOnScreenMidiInput() && !route.computerMidi))
                return "Every armed track needs a matching input and must be unfrozen.";
            else if (track.editLock != EditLock::none)
                return "Unlock the armed tracks before recording.";
            else if (route.isInternal() || track.hasInternalInput())
            {
                if (overdubbing || autoLooper || looperOnly)
                    return "Use ordinary or loop take recording for internal inputs.";
                if (route.midi || route.internalSource != track.internalInputSource || route.stereo != track.stereoInput ||
                    route.duplicateInput || route.input || route.rightInput)
                    return "The internal recording source changed. Check Track Settings.";
                if (const auto* problem = studio::internalInputProblem(state.tracks, track)) return problem;
                internalRows[static_cast<size_t>(route.track)] = studio::internalInputTrack(state.tracks, route.internalSource);
            }
        }
        if (overdubbing || autoLooper)
        {
            if (!std::isfinite(overdubRange.start) || !std::isfinite(overdubRange.end) ||
                overdubRange.start < 0 || overdubRange.end > maxTime)
                return "Choose a valid looper range.";
            region = overdubRange;
        }
        else if ((punch || loop) && state.range.valid())
            region = state.range;
        if (!asTake && punch && !loop && region.valid())
        {
            const auto timing = state.timing();
            const auto begin = timing.midiQuarterAtTime(region.start);
            const auto end = timing.midiQuarterAtTime(region.end);
            const auto audioLocked = std::any_of(state.clips.begin(), state.clips.end(), [&](const auto& clip) {
                return armed.contains(clip.track) && clip.lane == 0 && clip.editLock != EditLock::none &&
                       clip.start < region.end && clip.end() > region.start;
            });
            const auto midiLocked = std::any_of(state.midiClips.begin(), state.midiClips.end(), [&](const auto& clip) {
                return clip.takeLane == 0 && clip.editLock != EditLock::none && clip.beat < end && clip.end() > begin &&
                       std::any_of(routes.begin(), routes.end(), [&](const auto& route) {
                           return route.midi && state.tracks[static_cast<size_t>(route.track)].id == clip.track;
                       });
            });
            if (audioLocked || midiLocked) return studio::unlockPositionMessage;
        }
        first = region.valid() ? toFrame(region.start, rate) : frame;
        last = region.valid() ? toFrame(region.end, rate) : 0;
        if (region.valid() && last <= first)
            return "The recording range needs at least one audio frame.";
        if (!region.valid() && !asTake)
        {
            const auto start = first / rate;
            const auto firstBeat = state.timing().midiQuarterAtTime(start);
            for (const auto& route : routes)
            {
                const auto& track = state.tracks[static_cast<size_t>(route.track)];
                bool existing = false;
                for (const auto& clip : state.clips)
                    if (clip.track == route.track && clip.lane == 0 && clip.end() > start + std::min(0.0, track.recordingOffset))
                    {
                        if (clip.editLock != EditLock::none) return studio::unlockPositionMessage;
                        existing = true;
                    }
                for (const auto& clip : state.midiClips)
                    if (clip.track == track.id && clip.takeLane == 0 && clip.end() > firstBeat)
                    {
                        if (clip.editLock != EditLock::none) return studio::unlockPositionMessage;
                        existing = true;
                    }
                if (const auto found = state.trackAlternatives.find(track.id); existing && found != state.trackAlternatives.end() &&
                    found->second.stored.size() >= TrackAlternatives::maximumStored)
                    return "This track has reached its saved version limit. Remove a stored alternative first.";
            }
        }
        loopFrames = overdubbing || autoLooper ? last - first : 0;
        if ((overdubbing || autoLooper) && loopFrames <= 0)
            return "The looper needs at least one audio frame.";
        if (autoLooper && looperOnly && !resumeLooper && looperOptions.countInPerformance)
        {
            const auto timing = state.timing().atTime(first / rate);
            const auto bpm = timing.bpmAt(timing.quartersAt(first / rate));
            const auto performanceBars = looperOptions.performanceCountInBars > 0
                ? looperOptions.performanceCountInBars : countInBars;
            performanceLead = toFrame(juce::jlimit(0, 4, performanceBars) * timing.meter.numerator *
                                      timing.meter.beatSeconds(bpm), rate);
        }
        repeated = overdubbing || (!autoLooper && loop && region.valid());
        int passes = repeated ? Clip::maxTakeLane : 1;
        if ((repeated || asTake) && !overdubbing)
        {
            for (const auto& clip : state.clips)
                if (clip.lane > 0 && armed.contains(clip.track))
                {
                    passes = std::min(passes, Clip::maxTakeLane - clip.lane);
                    auto& lane = previewLanes[static_cast<size_t>(clip.track)];
                    lane = std::max(lane, clip.lane);
                }
            for (const auto& clip : state.midiClips)
                if (clip.takeLane > 0)
                    if (const auto route = std::find_if(routes.begin(), routes.end(), [&](const auto& item) {
                            return item.midi && state.tracks[static_cast<size_t>(item.track)].id == clip.track;
                        }); route != routes.end())
                    {
                        passes = std::min(passes, Clip::maxTakeLane - clip.takeLane);
                        auto& lane = previewLanes[static_cast<size_t>(route->track)];
                        lane = std::max(lane, clip.takeLane);
                    }
        }
        if (passes == 0)
            return "A track has reached the 64-take limit. Remove some takes first.";
        const auto midiRoutes = std::count_if(routes.begin(), routes.end(), [](const RecordRoute& route) { return route.midi; });
        if (midiRoutes > 0 && (repeated || asTake) && static_cast<size_t>(midiRoutes) == routes.size())
        {
            const auto available = std::max<int64_t>(0, 4096 - static_cast<int64_t>(state.midiClips.size()));
            passes = std::min(passes, static_cast<int>(available / midiRoutes));
            if (passes == 0)
                return "The project is too close to its MIDI clip limit for these armed tracks. Free some MIDI clips or disarm a MIDI track.";
        }
        int64_t bytesPerFrame = 0, sumBytes = 0;
        for (const auto& route : routes)
        {
            const auto printed = autoLooper && looperOnly;
            const auto channelBytes = static_cast<int64_t>(sizeof(float)) * (route.channels() + (printed ? 2 : 0));
            bytesPerFrame += channelBytes;
            if (route.channels() != 0 && overdubbing)
                sumBytes += loopFrames * (channelBytes + static_cast<int64_t>(sizeof(uint8_t)));
            if (autoLooper && !resumeLooper)
                sumBytes += toFrame(loopFrames * autoPasses / rate, projectRates.recording) *
                    (printed ? 2 * sizeof(float) : channelBytes);
        }
        auto maximum = toFrame(maxTime, rate) - first;
        if (autoLooper)
        {
            if (!looperOnly) maximum = std::min(maximum, loopFrames * Clip::maxTakeLane);
            else if (resumeLooper)
                maximum -= toFrame(autoLooperTake.performanceOffset, rate) +
                    autoLooperContinuationFrames(autoLooperTake.performanceEnd, loopFrames, rate);
            else if (autoLooperTake.hasLoop)
                maximum -= autoLooperTake.passes * loopFrames;
            last = first + maximum;
        }
        else if (region.valid())
        {
            auto requestedFrames = (last - first) * passes;
            if (repeated && !overdubbing && bytesPerFrame > 0)
            {
                // A take shares one audio source across passes. Keep it within the reload limit.
                requestedFrames = std::min(requestedFrames, toFrame(maxTime, rate));
                maximum = std::min(requestedFrames + toFrame(1.0, rate), toFrame(maxTime, rate));
            }
            else maximum = requestedFrames + toFrame(1.0, rate);
            last = requestedFrames + first;
        }
        const auto memoryBudget = availableMemory();
        canKeepOnDisk = !autoLooper && !overdubbing && !repeated && projectRates.recordingBits == 32 &&
            std::all_of(routes.begin(), routes.end(), [&](const RecordRoute& route) {
                return route.midi || state.tracks[static_cast<size_t>(route.track)].recordedInputEffect() == InputEffect::none;
            });
        auto bufferBudget = canKeepOnDisk && freeOnDisk >= 0 ? freeOnDisk :
            (overdubbing ? std::min(memoryBudget, recordingBufferLimit) : memoryBudget) - sumBytes;
        if (!overdubbing && bytesPerFrame > 0)
        {
            if (freeOnDisk >= 0) bufferBudget = std::min<int64_t>(bufferBudget, freeOnDisk);
            bufferBudget -= 4096 * static_cast<int64_t>(routes.size());
        }
        const auto affordable = bytesPerFrame == 0 ? maximum : static_cast<int64_t>((bufferBudget / bytesPerFrame) * rate / projectRates.recording);
        const auto maxFrames = static_cast<int64_t>(std::numeric_limits<int>::max() /
                                                   std::max(1.0, projectRates.recording / rate));
        // The spools also need room to capture latency after the last musical frame.
        const auto capacity = autoLooper && looperOnly ? std::min(affordable, maxFrames)
                                                        : std::min({affordable, maximum, maxFrames});
        length = static_cast<int>(std::max<int64_t>(0, capacity));
        recordingLength = static_cast<int>(toFrame(length / rate, projectRates.recording));
        recordingRate = projectRates.recording;
        workingRate = rate;
        revision = state.revision;
        audioSettingsRevision = settingsRevision;
        const auto usable = std::min<int64_t>(length, maximum);
        if (usable <= 0 || toFrame(usable / rate, recordingRate) == 0)
            return "The timeline or audio memory is full.";
        if ((overdubbing && usable < loopFrames) ||
            (autoLooper && !resumeLooper && usable <= loopFrames * autoPasses + performanceLead))
            return "The looper range exceeds the recording buffer.";
        streamsBacking = !(looperOnly && autoLooper) && std::any_of(state.clips.begin(), state.clips.end(),
            [](const Clip& clip) { return !clip.muted && clip.source && clip.source->disk; });
        // Start cold reads while the recording buffers and files are prepared.
        if (streamsBacking && !(region.valid() && countInBars > 0))
            mixer->prefetchRecordings(state, deviceOutputChannels, first, recordingLookAhead(rate), -1, 0);
    }
    if (!overdubbing && std::any_of(routes.begin(), routes.end(), [](const RecordRoute& route) { return !route.midi; }) &&
        !captureWriter.isThreadRunning() && !captureWriter.startThread())
        return "Could not start the recording writer.";
    std::vector<Take> prepared;
    for (const auto& route : routes)
    {
        Take take;
        take.route = route;
        if (workingRate != recordingRate && !route.midi &&
            (route.isInternal() || !route.lane(0).input || (route.stereo && !route.lane(1).input)))
            take.rateTransfer = std::make_shared<studio::CaptureRateTransfer>(autoLooper && looperOnly);
        if (route.isInternal())
        {
            take.route.internalTrack = internalRows[static_cast<size_t>(route.track)];
            take.route.monitorAudible = false;
            for (auto& samples : take.internalSamples) samples.resize(CaptureSpool::bufferFrames);
        }
        take.previewFirstLane = (repeated || asTake) && !overdubbing ? previewLanes[static_cast<size_t>(route.track)] + 1 : 0;
        if (route.midi)
        {
            take.start = first;
            take.aligned = true;
            take.events.reserve(MidiPattern::maxEvents);
        }
        else
        {
            if (overdubbing)
            {
                for (int lane = 0; lane < route.channels(); ++lane)
                {
                    take.samples[lane].resize(static_cast<size_t>(recordingLength));
                    take.layerSum[lane].resize(static_cast<size_t>(loopFrames));
                }
                take.layersMerged.resize(static_cast<size_t>(loopFrames));
            }
            else
            {
                const auto printed = autoLooper && looperOnly;
                const auto channels = printed ? 2 : route.channels();
                take.spool = std::make_shared<CaptureSpool>(captureWriter, recordingRate, channels, canKeepOnDisk);
                take.canKeepOnDisk = canKeepOnDisk;
                if (!take.spool->ready()) return "Could not create a temporary recording file.";
                if (printed)
                {
                    take.drySpool = std::make_shared<CaptureSpool>(captureWriter, recordingRate, route.channels());
                    take.dryOmitted = !take.drySpool->ready();
                }
                if (autoLooper && !resumeLooper) take.autoLoopCapture = std::make_shared<AutoLoopCapture>();
                for (int lane = 0; lane < route.channels(); ++lane)
                    take.samples[lane].resize(CaptureSpool::bufferFrames);
                for (int lane = 0; lane < channels; ++lane)
                {
                    if (printed) take.processed[lane].resize(CaptureSpool::bufferFrames);
                    if (take.autoLoopCapture)
                        take.autoLoopCapture->samples[lane].resize(static_cast<size_t>(toFrame(loopFrames * autoPasses / rate, recordingRate)));
                }
            }
        }
        prepared.push_back(std::move(take));
    }
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || state.revision != revision || settingsRevision != audioSettingsRevision)
        return "The project changed before recording could start.";
    for (const auto& route : routes)
        if (!route.available(directInputChannels, playbackGeneration()))
            return "An input became unavailable.";
    auto surface = std::make_shared<RecordingSurface>();
    surface->channels.reserve(state.tracks.size());
    for (const auto& track : state.tracks) surface->channels.push_back(surfaceChannel(track));
    surface->masterGain = state.master.mix.gain;
    surface->looping = overdubbing;
    const auto phaseOffset = resumeLooper && autoLooperPlaybackTime >= 0
        ? std::llround(autoLooperPlaybackTime * rate) % loopFrames : 0;
    if (resumeOverdub)
    {
        if (!resumeMix || resumeMix->layers.size() != static_cast<size_t>(loopFrames) ||
            resumeOverdub->samples[0].size() < static_cast<size_t>(toFrame(loopFrames / rate, recordingRate)))
            return "The recording changed before the overdub could start.";
        const auto remaining = toFrame(maxTime, rate) - first - phaseOffset - toFrame(autoLooperTake.performanceOffset, rate) -
            autoLooperContinuationFrames(autoLooperTake.performanceEnd, loopFrames, rate);
        resumeOverdub->start = loopFrames - phaseOffset;
        if (resumeOverdub->start + loopFrames > std::min<int64_t>(length, remaining))
            return "The looper range exceeds the recording buffer.";
        last = first + remaining;
        looperOverdubs.push_back(std::move(*resumeOverdub));
        overdubMix = std::move(*resumeMix);
        recordingLooperBars = autoLooperTake.bars;
    }
    serviceDeviceTouches(true);
    resetScenePlayback();
    stopLauncherCapture();
    sceneCapturing = false;
    takes = std::move(prepared);
    previewSource.reset();
    continuingLooper = resumeLooper;
    looperPhaseOffset = phaseOffset;
    autoLooperPlaybackTime = -1;
    countInTempo = state.timing().atTime(first / rate);
    countInTempo.bpm = countInTempo.bpmAt(countInTempo.quartersAt(first / rate));
    countInLength = toFrame(juce::jlimit(0, 4, countInBars) * countInTempo.meter.numerator *
                            countInTempo.meter.beatSeconds(countInTempo.bpm), rate);
    countInRemaining = countInLength;
    requestedStop = -1;
    stopAfterCaptureRecovery = false;
    captureRange = region;
    captureStart = first;
    captureEnd = last;
    recordPasses = repeated;
    recordInTakeLane = asTake;
    loopOverdub = overdubbing;
    autoLoopPasses = autoPasses;
    looperClickSuppressed = false;
    looperBusPeaks = {};
    liveAutoLooperMix.reset();
    liveAutoLooperPlan.reset();
    liveAutoLooperCleanupStarted = false;
    performanceCountInFrames = performanceLead;
    backingOffset = first;
    midiCaptureClock.reset();
    if (frame != first || (captureRange.valid() && countInRemaining > 0))
    {
        deviceBridge->reset();
        mixer->reset(true);
        resetPlugins();
    }
    if (!region.valid() && !asTake)
        for (const auto& route : routes)
            if (route.midi)
            {
                mixer->resetTrackMidi(static_cast<size_t>(route.track));
                const auto& instrument = state.tracks[static_cast<size_t>(route.track)].instrument;
                if (instrument && instrument->live) instrument->live->requestReset();
            }
    frame = first;
    auditionTrack = -1;
    mixer->setAudition(-1, 0);
    nextBackingLookAhead = std::numeric_limits<int64_t>::max();
    if (streamsBacking)
    {
        const auto preroll = region.valid() ? std::max<int64_t>(0, first - countInRemaining) : first;
        prefetchRecordBacking(deviceOutputChannels, preroll, preroll, 0);
    }
    captureRate = projectRates.recording;
    captureCapacity = length;
    captured = 0;
    recordingReport = {};
    meterRefreshNeeded.store(true, std::memory_order_relaxed);
    missedCaptureFrames = 0;
    missedDeviceFraction = 0;
    captureRecoveryState.store(0, std::memory_order_relaxed);
    recordingSurface.store(std::move(surface), std::memory_order_release);
    captureEpoch.fetch_add(1, std::memory_order_release);
    captureClockActive.store(true, std::memory_order_release);
    playing = capturing = true;
    publishPosition();
    return {};
}

catch (const std::bad_alloc&)
{
    return "Windows could not allocate the recording buffer.";
}

int Session::recordingFrame(int workingFrame) const
{
    return static_cast<int>(toFrame(workingFrame / rate, captureRate));
}

bool Session::mayRetryTake() const
{
    if (!capturing || requestedStop >= 0 || stopAfterCaptureRecovery || loopOverdub || autoLoopPasses > 0 || countInRemaining > 0 || captured == 0)
        return false;
    if (recordPasses || recordInTakeLane) return true;
    for (const auto& take : takes)
    {
        const auto track = take.route.track;
        const auto id = state.tracks[static_cast<size_t>(track)].id;
        if (std::any_of(state.clips.begin(), state.clips.end(), [&](const auto& clip) {
                return clip.track == track && clip.lane == Clip::maxTakeLane;
            }) || std::any_of(state.midiClips.begin(), state.midiClips.end(), [&](const auto& clip) {
                return clip.track == id && clip.takeLane == Clip::maxTakeLane;
            })) return false;
    }
    return true;
}

bool Session::canRetryTake() const
{
    const std::scoped_lock guard(mutex);
    return mayRetryTake();
}

std::optional<double> Session::requestRetryTake()
{
    const std::scoped_lock guard(mutex);
    if (!mayRetryTake()) return {};
    recordInTakeLane = true;
    stopRecordingLocked();
    return captureStart / rate;
}

void Session::requestRecordingStop()
{
    const std::scoped_lock guard(mutex);
    stopRecordingLocked();
}

void Session::stopRecordingLocked()
{
    if (!capturing || requestedStop >= 0 || stopAfterCaptureRecovery)
        return;
    // Keep any callback already queued ahead of the stop boundary. The device
    // thread advances the take through that block before applying the stop.
    if ((captureRecoveryState.fetch_or(recoveryStopping, std::memory_order_acq_rel) & recoveryPending) != 0)
    {
        stopAfterCaptureRecovery = true;
        return;
    }
    setRecordingStopFrame();
}

void Session::setRecordingStopFrame()
{
    if (!capturing || requestedStop >= 0) return;
    requestedStop = captureRange.valid() ? backingOffset : frame;
    if (countInRemaining > 0 || captured == 0)
    {
        countInRemaining = 0;
        capturing = playing = false;
        publishPosition();
        captureClockActive.store(false, std::memory_order_relaxed);
    }
}

bool Session::hasRecording() const { const std::scoped_lock guard(mutex); return !takes.empty(); }
bool Session::hasMidiRecordingOverflow() const
{
    const std::scoped_lock guard(mutex);
    return std::any_of(takes.begin(), takes.end(), [](const Take& take) { return take.midiOverflow; });
}
bool Session::isRecording() const { const std::scoped_lock guard(mutex); return capturing; }
bool Session::isLoopOverdubbing() const { const std::scoped_lock guard(mutex); return loopOverdub && !takes.empty(); }
