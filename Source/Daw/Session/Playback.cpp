#include "../Session.h"
#include "../HardwareInsertEngine.h"
#include "../Mixer.h"
#include "../LauncherPlayback.h"
#include "../PluginHost.h"
#include "../RateBridge.h"
#include "SessionDetail.h"

using SessionDetail::toFrame;
using SessionDetail::recordingLookAhead;
using SessionDetail::outputWindow;

namespace
{
constexpr double recordingReadTimeoutMs = 100.0;
}

void Session::seek(double seconds)
{
    const std::scoped_lock guard(mutex);
    if (hardwareInsert->armed || hardwareInsert->probing) resetHardwareInsert(studio::HardwareFault::transport);
    lastFaderWrite.reset();
    if (!takes.empty())
        return;
    serviceDeviceTouches(true);
    resetScenePlayback();
    clearRecentAudio();
    frame = toFrame(juce::jlimit(0.0, maxTime, seconds), rate);
    if (playing) playbackStartDeadline = juce::Time::getMillisecondCounterHiRes() + recordingReadTimeoutMs;
    mixer->prefetchRecordings(playbackArrangement(), deviceOutputChannels, frame, recordingLookAhead(rate), auditionTrack, auditionLane);
    publishPosition();
    deviceBridge->reset();
    mixer->reset();
    resetPlugins();
}

void Session::jump(double seconds)
{
    const std::scoped_lock guard(mutex);
    if (hardwareInsert->armed || hardwareInsert->probing) resetHardwareInsert(studio::HardwareFault::transport);
    if (!takes.empty())
        return;
    serviceDeviceTouches(true);
    resetScenePlayback();
    clearRecentAudio();
    const auto end = playing && !playbackLoopRange().valid()
        ? std::max<int64_t>(0, Mixer::endFrame(playbackArrangement(), rate, auditionTrack, auditionLane, deviceOutputChannels, false, &hardwareOutputs, &playbackArrangement() == &state) - 1)
        : toFrame(maxTime, rate);
    frame = juce::jlimit<int64_t>(0, end, frame + toFrame(seconds, rate));
    if (playing) playbackStartDeadline = juce::Time::getMillisecondCounterHiRes() + recordingReadTimeoutMs;
    mixer->prefetchRecordings(playbackArrangement(), deviceOutputChannels, frame, recordingLookAhead(rate), auditionTrack, auditionLane);
    publishPosition();
    deviceBridge->reset();
    mixer->reset();
    resetPlugins();
}

void Session::togglePlayback() { changePlayback(false); }
void Session::pausePlayback() { changePlayback(true); }

void Session::changePlayback(bool pauseOnly)
{
    const std::scoped_lock guard(mutex);
    if (pauseOnly && !playing) return;
    lastFaderWrite.reset();
    if (!takes.empty())
        return;
    if (hardwareInsert->probing) resetHardwareInsert(studio::HardwareFault::transport);
    if (playing)
    {
        if (hardwareInsert->armed) resetHardwareInsert(studio::HardwareFault::transport);
        serviceDeviceTouches(true);
        playing = false;
        if (std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) { return track.isMidi; }))
        {
            mixer->resetMidi();
            resetPlugins();
        }
        return;
    }
    if (activeScene || queuedScene || hasLauncherPlayback())
    {
        deviceBridge->reset();
        if (activeScene) playbackStartDeadline = juce::Time::getMillisecondCounterHiRes() + recordingReadTimeoutMs;
        playing = true;
    }
    else beginPlayback();
    serviceDeviceTouches(false);
}

TimeRange Session::playbackLoopRange() const
{
    if (!loop || !state.range.valid()) return {};
    if (drummerSongPreview && drummerSongPreview->project.revision == state.revision)
    {
        const auto preview = drummerSongPreview->range;
        if (preview.start >= state.range.end || preview.end <= state.range.start) return {};
    }
    return state.range;
}

void Session::beginPlayback(TimeRange preferred)
{
    const auto range = playbackLoopRange();
    const auto first = range.valid() ? toFrame(range.start, rate) : 0;
    const auto end = range.valid() ? toFrame(range.end, rate) :
        Mixer::endFrame(playbackArrangement(), rate, auditionTrack, auditionLane, deviceOutputChannels, false, &hardwareOutputs, !preferred.valid() && &playbackArrangement() == &state);
    const auto start = preferred.valid() ? std::max(first, toFrame(preferred.start, rate)) : first;
    const auto limit = preferred.valid() ? std::min(end, toFrame(preferred.end, rate)) : end;
    if (frame >= limit || frame < start)
    {
        frame = start;
        publishPosition();
        mixer->reset();
        resetPlugins();
    }
    deviceBridge->reset();
    playbackEnd = {};
    nextRecordingLookAhead = frame;
    mixer->prefetchRecordings(playbackArrangement(), deviceOutputChannels, frame, recordingLookAhead(rate), auditionTrack, auditionLane);
    playbackStartDeadline = juce::Time::getMillisecondCounterHiRes() + recordingReadTimeoutMs;
    playing = end > first;
}

void Session::stop()
{
    const std::scoped_lock guard(mutex);
    if (hardwareInsert->armed || hardwareInsert->probing) resetHardwareInsert(studio::HardwareFault::transport);
    lastFaderWrite.reset();
    previewSource.reset();
    serviceDeviceTouches(true);
    resetScenePlayback();
    sceneCapturing = false;
    stopLauncherCapture();
    autoLooperPlaybackTime = -1;
    playing = false;
    capturing = false;
    countInRemaining = 0;
    captureClockActive.store(false, std::memory_order_relaxed);
    frame = 0;
    publishPosition();
    deviceBridge->reset();
    mixer->reset();
    resetPlugins();
}

void Session::resetPlugins()
{
    const auto reset = [](const Track& track) {
        if (track.instrument && track.instrument->live)
            track.instrument->live->reset();
        for (const auto& slot : track.plugins)
            if (slot.live)
                slot.live->reset();
    };
    for (const auto& track : state.tracks)
        reset(track);
    reset(state.master);
}

namespace
{
void requestBoundaryResets(const Arrangement& state, bool loopWrap)
{
    const auto reset = [loopWrap](const Track& track) {
        if (track.instrument && track.instrument->live) track.instrument->live->requestReset();
        for (const auto& slot : track.plugins)
            if (slot.live && !(loopWrap && track.mix.effectsEnabled && !track.frozen && !slot.bypassed &&
                               slot.live->continuesAcrossLoops()))
                slot.live->requestReset();
    };
    for (const auto& track : state.tracks)
        reset(track);
    reset(state.master);
}
}

void Session::resetPluginsAtBoundary()
{
    requestBoundaryResets(state, false);
}

double Session::songLength() const
{
    const std::scoped_lock guard(mutex);
    return Mixer::endFrame(state, rate) / rate;
}

double Session::position() const
{
    return visiblePosition.load(std::memory_order_relaxed);
}

void Session::publishPosition()
{
    const auto displayFrame = capturing && captureRange.valid() && countInRemaining > 0
        ? std::max<int64_t>(0, captureStart - countInRemaining) : frame;
    visiblePosition.store(displayFrame / rate, std::memory_order_relaxed);
}

bool Session::isPlaying() const { return playing.load(std::memory_order_relaxed); }

int64_t Session::nextSceneBoundary(SceneQuantize grid) const
{
    const auto timing = state.timing();
    const auto seconds = (frame + 0.5) / rate;
    const auto bar = std::floor(timing.barAtTime(seconds) + 1.0e-8);
    auto next = timing.timeAtBar(bar + 1);
    if (grid == SceneQuantize::beat)
    {
        const auto start = timing.quarterAtBar(bar);
        const auto beat = 4.0 / timing.atBar(bar).meter.denominator;
        const auto offset = std::floor((timing.quarterAtTime(seconds) - start) / beat + 1.0e-8) + 1;
        next = std::min(next, timing.timeAtQuarter(start + offset * beat));
    }
    const auto loopRange = activeScene ? activeScene->range : playbackLoopRange();
    if (loopRange.valid()) next = std::min(next, loopRange.end);
    return std::max(frame, toFrame(next, rate));
}

bool Session::launchScene(TimeRange span, SceneQuantize grid, bool repeat)
{
    const std::scoped_lock guard(mutex);
    if (looperOnly || !takes.empty() || takeAuditionStart || !span.valid() || span.start < 0 || span.end > maxTime ||
        !std::isfinite(span.start) || !std::isfinite(span.end) || toFrame(span.end, rate) <= toFrame(span.start, rate))
        return false;
    const auto wasPlaying = playing && (!queuedScene || queuedScene->preservePlayback);
    queuedScene = Scene{span, repeat, auditionTrack, auditionLane, wasPlaying, grid, {}};
    sceneBoundary = frame;
    if (wasPlaying && grid != SceneQuantize::immediate) sceneBoundary = nextSceneBoundary(grid);
    mixer->prefetchRecordings(playbackArrangement(), deviceOutputChannels, toFrame(span.start, rate), recordingLookAhead(rate),
                              queuedScene->track, queuedScene->lane);
    if (!wasPlaying) deviceBridge->reset();
    playing = true;
    return true;
}

bool Session::auditionTakeRange(int track, int lane, TimeRange span, bool repeat, uint64_t revision)
{
    const std::scoped_lock guard(mutex);
    if (looperOnly || !takes.empty() || sceneCapturing || state.revision != revision || lane <= 0 ||
        !juce::isPositiveAndBelow(track, state.tracks.size()) || state.tracks[static_cast<size_t>(track)].frozen ||
        (!takeAuditionStart && (activeScene || queuedScene)) || !span.valid() || span.start < 0 || span.end > maxTime ||
        !std::isfinite(span.start) || !std::isfinite(span.end) || toFrame(span.end, rate) <= toFrame(span.start, rate))
        return false;
    if (!takeAuditionStart) takeAuditionStart = frame;
    const auto wasPlaying = playing && (!queuedScene || queuedScene->preservePlayback);
    queuedScene = Scene{span, repeat, track, lane, wasPlaying, SceneQuantize::immediate, {}};
    sceneBoundary = frame;
    mixer->prefetchRecordings(playbackArrangement(), deviceOutputChannels, toFrame(span.start, rate), recordingLookAhead(rate), track, lane);
    if (!wasPlaying) deviceBridge->reset();
    playing = true;
    return true;
}

void Session::endTakeRangeAudition()
{
    const std::scoped_lock guard(mutex);
    if (!takeAuditionStart) return;
    frame = *takeAuditionStart;
    resetScenePlayback();
    playing = false;
    publishPosition();
    deviceBridge->reset();
    mixer->reset();
    resetPlugins();
}

void Session::resetScenePlayback()
{
    if (takeAuditionStart)
    {
        takeAuditionStart.reset();
        auditionTrack = -1;
        auditionLane = 0;
        mixer->setAudition(-1, 0);
    }
    activeScene.reset();
    queuedScene.reset();
    clearLauncherPlayback();
    // Control thread can now release inactive media.
    launcherPlayback->reclaim();
    playbackTransition = {};
    nextRecordingLookAhead = 0;
    playbackStartDeadline.reset();
    loopReadyDeadline.reset();
    sceneNewSegment = true;
}

void Session::recordScenePerformance(bool enabled)
{
    const std::scoped_lock guard(mutex);
    if (enabled)
    {
        if (!takes.empty() || looperOnly || takeAuditionStart) return;
        if (sceneCaptureCount != 0 && sceneCaptureRevision != state.revision) return;
        if (sceneCaptureCount == 0) sceneCaptureRevision = state.revision;
        sceneNewSegment = true;
    }
    sceneCapturing = enabled;
}

void Session::clearScenePerformance()
{
    const std::scoped_lock guard(mutex);
    sceneCapturing = false;
    sceneCaptureCount = 0;
}

Session::SceneLauncherState Session::sceneLauncherState() const
{
    const std::scoped_lock guard(mutex);
    return {activeScene ? std::optional{activeScene->range} : std::nullopt,
            queuedScene ? std::optional{queuedScene->range} : std::nullopt, sceneCaptureCount, sceneCapturing};
}

void Session::recordSceneFrames(int64_t first, int count)
{
    if (!sceneCapturing || count == 0) return;
    if (state.revision != sceneCaptureRevision)
    {
        sceneCapturing = false;
        return;
    }
    const TimeRange range {first / rate, (first + count) / rate};
    if (!sceneNewSegment && sceneCaptureCount > 0 && std::abs(sceneCapture[sceneCaptureCount - 1].end - range.start) < 1e-8)
    {
        sceneCapture[sceneCaptureCount - 1].end = range.end;
        return;
    }
    if (sceneCaptureCount >= sceneCapture.size())
    {
        sceneCapturing = false;
        return;
    }
    sceneCapture[sceneCaptureCount++] = range;
    sceneNewSegment = false;
}

void Session::renderPlayback(float* const* outputs, int channels, int count, MixerInput* input)
{
    Mixer::silence(outputs, channels, count);
    const auto& project = playbackArrangement();
    const auto range = playbackLoopRange();
    const auto projectFirst = range.valid() ? toFrame(range.start, rate) : 0;
    const auto loopEnd = range.valid() ? toFrame(range.end, rate) : 0;
    const auto projectRepeat = loopEnd > projectFirst;
    const auto outputChannels = std::min(OutputControl::maxChannels, channels);
    const auto renderMonitoring = [&](int offset) {
        recentAudioClock.reset();
        if (input || std::any_of(state.tracks.begin(), state.tracks.end(), [](const Track& track) { return track.isMidi; }))
        {
            auto output = outputWindow<OutputControl::maxChannels>(outputs, channels, offset);
            mixer->render(state, output.data(), outputChannels, count - offset, frame, false, input, offset);
        }
    };
    const auto readyAt = [&](int64_t destination, int frames, int track, int lane, std::optional<double>& deadline) {
        if (mixer->prefetchRecordings(project, outputChannels, destination, frames, track, lane)) return true;
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (!deadline) deadline = now + recordingReadTimeoutMs;
        return now >= *deadline;
    };
    std::optional<int64_t> preparedLoopStart;
    const auto sceneDue = [&] {
        return queuedScene && (frame >= sceneBoundary ||
            (queuedScene->grid == SceneQuantize::immediate && queuedScene->readyDeadline.has_value()));
    };
    if (playbackStartDeadline && !sceneDue())
    {
        const auto first = activeScene ? toFrame(activeScene->range.start, rate) : projectFirst;
        const auto end = activeScene ? toFrame(activeScene->range.end, rate) : loopEnd;
        const auto repeat = activeScene ? activeScene->repeat : projectRepeat;
        const auto destination = repeat && (frame < first || frame >= end) ? first : frame;
        const auto remaining = end > destination ? static_cast<int>(std::min<int64_t>(count, end - destination)) : count;
        if (!readyAt(destination, remaining, auditionTrack, auditionLane, playbackStartDeadline))
        {
            renderMonitoring(0);
            return;
        }
        if (repeat && destination != frame) preparedLoopStart = destination;
        playbackStartDeadline.reset();
    }
    auto projectEnd = loopEnd;
    if (!projectRepeat)
    {
        auto& cached = playbackEnd;
        if (cached.project != &project || cached.revision != project.revision || cached.track != auditionTrack ||
            cached.lane != auditionLane || cached.channels != outputChannels || cached.remaining <= 0 || frame + count >= cached.end)
        {
            const auto end = Mixer::endFrame(project, rate, auditionTrack, auditionLane, outputChannels, true, &hardwareOutputs, &project == &state);
            cached = {&project, project.revision, auditionTrack, auditionLane, outputChannels, static_cast<int>(rate / 10), end};
        }
        cached.remaining -= count;
        projectEnd = hardwarePlaybackEnd(cached.end);
    }
    for (int offset = 0; offset < count;)
    {
        bool sceneWaiting = false;
        if (sceneDue())
        {
            const auto destination = toFrame(queuedScene->range.start, rate);
            const auto remaining = std::min<int64_t>(count - offset, toFrame(queuedScene->range.end, rate) - destination);
            if (readyAt(destination, static_cast<int>(remaining), queuedScene->track, queuedScene->lane, queuedScene->readyDeadline))
            {
                clearLauncherPlayback();
                activeScene = std::exchange(queuedScene, std::nullopt);
                auditionTrack = activeScene->track;
                auditionLane = activeScene->lane;
                mixer->setAudition(auditionTrack, auditionLane);
                playbackStartDeadline.reset();
                loopReadyDeadline.reset();
                preparedLoopStart.reset();
                frame = destination;
                nextRecordingLookAhead = frame;
                sceneNewSegment = true;
                mixer->reset(true);
                resetPluginsAtBoundary();
            }
            else if (!queuedScene->preservePlayback)
            {
                renderMonitoring(offset);
                break;
            }
            else
                sceneWaiting = true;
        }
        const auto first = activeScene ? toFrame(activeScene->range.start, rate) : projectFirst;
        const auto end = activeScene ? toFrame(activeScene->range.end, rate) : projectEnd;
        const auto repeat = activeScene ? activeScene->repeat : projectRepeat;
        if (repeat && (frame < first || frame >= end))
        {
            const auto remaining = static_cast<int>(std::min<int64_t>(count - offset, end - first));
            if (preparedLoopStart != first && !readyAt(first, remaining, auditionTrack, auditionLane, loopReadyDeadline))
            {
                renderMonitoring(offset);
                break;
            }
            loopReadyDeadline.reset();
            preparedLoopStart = first;
            const auto loopWrap = frame == end;
            moveLauncherAcrossLoop(frame, first);
            frame = first;
            if (sceneWaiting && queuedScene->grid != SceneQuantize::immediate)
            {
                sceneBoundary = nextSceneBoundary(queuedScene->grid);
                sceneWaiting = sceneBoundary <= frame;
            }
            nextRecordingLookAhead = frame;
            sceneNewSegment = true;
            // The listener hears a continuous signal across a normal wrap.
            mixer->reset(true, loopWrap);
            requestBoundaryResets(state, loopWrap);
        }
        if (sceneWaiting && queuedScene->grid != SceneQuantize::immediate && frame >= sceneBoundary && frame < end)
        {
            sceneBoundary = nextSceneBoundary(queuedScene->grid);
            sceneWaiting = sceneBoundary <= frame;
        }
        updateLauncherPlayback();
        const auto liveLauncher = hasLauncherPlayback();
        const auto playbackLimit = !repeat && !activeScene && liveLauncher ? toFrame(maxTime, rate) : end;
        const auto sceneLimit = queuedScene && !sceneWaiting
            ? (repeat ? std::min(playbackLimit, sceneBoundary) : sceneBoundary) : playbackLimit;
        const auto boundary = liveLauncher ? nextLauncherPlaybackBoundary(sceneLimit) : sceneLimit;
        if (!sceneWaiting && (repeat || queuedScene) && boundary - frame <= toFrame(0.15, rate) + count)
        {
            const auto destination = queuedScene && sceneBoundary <= boundary ? toFrame(queuedScene->range.start, rate) : first;
            const auto lead = boundary - frame;
            auto& prefetch = playbackTransition;
            if (prefetch.project != &project || prefetch.revision != project.revision || prefetch.destination != destination ||
                prefetch.boundary != boundary || lead > prefetch.lead || prefetch.lead - lead >= toFrame(0.04, rate))
            {
                const auto* scene = queuedScene && sceneBoundary <= boundary ? &*queuedScene : nullptr;
                const auto horizon = std::max(count, recordingLookAhead(rate));
                mixer->prefetchRecordings(project, outputChannels, destination, horizon,
                                          scene ? scene->track : auditionTrack, scene ? scene->lane : auditionLane);
                if (scene && scene->preservePlayback && repeat && end - frame <= horizon + count)
                    mixer->prefetchRecordings(project, outputChannels, first, horizon, auditionTrack, auditionLane);
                prefetch = {&project, project.revision, destination, boundary, lead};
            }
        }
        if (frame >= nextRecordingLookAhead && boundary > frame)
        {
            const auto lookAhead = std::min<int64_t>(boundary - frame, recordingLookAhead(rate) + count);
            mixer->prefetchRecordings(project, outputChannels, frame, static_cast<int>(lookAhead), auditionTrack, auditionLane);
            nextRecordingLookAhead = frame + toFrame(0.04, rate);
        }
        const auto size = static_cast<int>(std::min<int64_t>(count - offset, std::max<int64_t>(0, boundary - frame)));
        if (size == 0)
        {
            renderMonitoring(offset);
            break;
        }
        auto output = outputWindow<OutputControl::maxChannels>(outputs, channels, offset);
        recentAudioClock = RecentAudioClock{frame, offset, true};
        const auto sources = liveLauncher ? std::optional{launcherMixSources(size)} : std::nullopt;
        const auto cycle = repeat ? juce::Range<int64_t>{first, end} : juce::Range<int64_t>{};
        mixer->render(project, output.data(), outputChannels, size, frame, true, input, offset,
                      nullptr, false, {}, false, sources ? &*sources : nullptr, nullptr, cycle);
        renderClick(outputs, channels, size, frame, click, offset);
        if (activeScene) recordSceneFrames(frame, size);
        captureLauncherFrames(project, size);
        frame += size;
        offset += size;
        if (activeScene && !repeat && !queuedScene && frame >= end)
        {
            mixer->resetMidi();
            for (const auto& track : project.tracks)
                if (track.instrument && track.instrument->live)
                    track.instrument->live->requestReset();
        }
    }
    if (frame >= toFrame(maxTime, rate) && !projectRepeat)
        clearLauncherPlayback();
    if (queuedScene || hasLauncherPlayback()) playing = true;
    else if (activeScene)
    {
        playing = activeScene->repeat || frame < toFrame(activeScene->range.end, rate);
        if (!playing) activeScene.reset();
    }
    else playing = projectRepeat || frame < projectEnd;
}

const Arrangement& Session::playbackArrangement() const
{
    return drummerSongPreview && drummerSongPreview->project.revision == state.revision
        ? drummerSongPreview->project : state;
}

bool Session::setDrummerSongPreview(Arrangement project, const juce::Uuid& id, TimeRange range, float gain)
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || project.revision != state.revision || project.tracks.size() != state.tracks.size() ||
        !range.valid() || range.start < 0 || range.end > maxTime || !std::isfinite(gain))
        return false;
    const auto target = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const auto& track) { return track.id == id; });
    if (target == state.tracks.end() || !target->isMidi || target->frozen) return false;
    const auto index = static_cast<size_t>(target - state.tracks.begin());
    auto& drums = project.tracks[index];
    if (drums.id != id) return false;
    const auto trackGain = drums.mix.gain;
    drums.mix.gain = trackGain * std::clamp(gain, 0.0f, 1.0f);
    mixer->resetTrackMidi(index);
    if (target->instrument && target->instrument->live) target->instrument->live->requestReset();
    mixer->reserveMidiClips(project.midiClips.size());
    drummerSongPreview = DrummerSongPreview{std::move(project), index, range, trackGain};
    playbackEnd = {};
    return true;
}

bool Session::startDrummerSongPlayback()
{
    const std::scoped_lock guard(mutex);
    if (!takes.empty() || !drummerSongPreview || drummerSongPreview->project.revision != state.revision) return false;
    lastFaderWrite.reset();
    if (!playing) beginPlayback(drummerSongPreview->range);
    return playing;
}

void Session::setDrummerSongPreviewGain(float gain)
{
    const std::scoped_lock guard(mutex);
    if (drummerSongPreview && std::isfinite(gain))
        drummerSongPreview->project.tracks[drummerSongPreview->track].mix.gain =
            drummerSongPreview->trackGain * std::clamp(gain, 0.0f, 1.0f);
}

void Session::clearDrummerSongPreview()
{
    const std::scoped_lock guard(mutex);
    if (!drummerSongPreview) return;
    if (drummerSongPreview->project.revision == state.revision)
    {
        const auto index = drummerSongPreview->track;
        mixer->resetTrackMidi(index);
        const auto& track = state.tracks[index];
        if (track.instrument && track.instrument->live) track.instrument->live->requestReset();
    }
    drummerSongPreview.reset();
}
