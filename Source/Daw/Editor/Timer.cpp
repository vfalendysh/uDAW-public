#include "Editor.h"
#include "ConsoleHost.h"
#include "../TrackSettings.h"
#include "../LevelMetersView.h"
#include "../TunerView.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
 #undef MessageBox
#endif

namespace studio::app
{
void Editor::timerCallback()
{
    scrollTrackMarquee();
    scrollTrackLaneDrag();
    scrollInlineDrag();
    syncNavigatorPosition();
    if (projectOpenJob)
    {
        updateProjectOpen();
        return;
    }
    if (const auto now = juce::Time::getMillisecondCounter(); now - lastOutputTooltip >= 500)
    {
        lastOutputTooltip = now;
        // Keep the readings still while the user is reading the tooltip.
        if (!outputDeviceLabel.isMouseOver() && !outputVolume.isMouseOverOrDragging(true))
            updateOutputTooltip();
    }
    if (volumeChangeTime && juce::Time::getMillisecondCounter() - *volumeChangeTime >= 350)
        saveOutputVolume();
    refreshClipLauncherPlayback();
    if (const auto issue = session.refreshPluginTails(); issue.isNotEmpty()) setStatus(issue);
    if (const auto issue = looperSession.refreshPluginTails(); issue.isNotEmpty()) setStatus(issue);
    updatePerformance();
    finishDrummer();
    finishBounce();
    updateExport();
    processSurfaceEvents();
    processOscControl();
    if (session.updateDeviceTouchWrite()) midiEdited();
    if (session.takeAutomationFollowNotice())
        setStatus("Some device automation stayed on its source track because the destination has no unique matching parameter.");
    revealTouchedPluginLane();
    juce::Uuid consoleId = juce::Uuid::null();
    auto* consoleEq = consoleSpectrum(consoleId);
    const auto mixerSpectrum = mixerView.wantsSpectrum() || (consoleEq && consoleId.isNull());
    const auto showVisualization = masterVisualizer.wantsSignal() && MasterVisualizer::usesMasterOutput(masterVisualizer.currentMode());
    const auto needsMasterSignal = mixerSpectrum || showVisualization;
    if (needsMasterSignal != capturingSpectrum)
    {
        capturingSpectrum = needsMasterSignal;
        session.enableMasterSpectrum(needsMasterSignal);
    }
    const auto analyseSpectrum = ++spectrumTick % 2 == 0;
    const auto visualSpectrum = masterVisualizer.wantsSpectrum();
    if ((analyseSpectrum && mixerSpectrum) || (showVisualization && (!visualSpectrum || analyseSpectrum)))
    {
        const auto outputSpectrum = session.masterSpectrum();
        const auto fft = analyseSpectrum && (mixerSpectrum || visualSpectrum) && outputSpectrum.rate > 0
            ? std::optional{MasterSpectrum::analyse(outputSpectrum)} : std::nullopt;
        if (analyseSpectrum && mixerView.wantsSpectrum()) mixerView.setSpectrum(fft);
        if (analyseSpectrum && consoleEq && consoleId.isNull()) consoleEq->setSpectrum(fft);
        if (showVisualization && (!visualSpectrum || analyseSpectrum))
            masterVisualizer.update(outputSpectrum, fft ? &*fft : nullptr);
    }
    updateTrackSpectra(analyseSpectrum);
    updateAnalysisLanes(analyseSpectrum);
    const auto now = juce::Time::getMillisecondCounter();
    if (!session.hasRecording())
    {
        const auto generation = session.playbackGeneration();
        const auto changed = generation != inputPlaybackGeneration;
        const auto event = captureDevices.takeDeviceChange();
        const bool retry = (event || captureDevices.reconnect.pending) &&
            captureDevices.reconnect.due(now, event, preferencesWindow != nullptr || session.isPlaying() ||
                takeFinishThread.joinable() || looperSession.isPlaying() || looperSession.hasRecording() ||
                looperFinishThread.joinable() ||
                looperSession.autoLooperProgress().phase == Session::AutoLooperPhase::auditioning);
        if (changed || retry)
        {
            // A stopped USB stream can have exactly the same name and channels
            // after reconnect. Retire its queues before inspecting the driver.
            const auto stopped = [](const RecordRoute& route) {
                return (route.input && !route.input->available()) ||
                       (route.rightInput && !route.rightInput->available());
            };
            if (changed || lastMonitoringError.isNotEmpty() ||
                std::any_of(openCaptureRoutes.begin(), openCaptureRoutes.end(), stopped))
                stopMonitoring();
            if (retry)
            {
                // Do not close a working output or switch to a different device.
                if (!devices.getCurrentAudioDevice() && devices.retry.previous.outputDeviceName.isNotEmpty())
                {
                    const auto error = devices.retry.reopen(devices, false, [this] {
                        stopMonitoring();
                        releaseAutoLooperInput();
                    });
                    if (error.isNotEmpty()) setStatus(error);
                }
                captureDevices.refreshAsioDrivers();
            }
            inputPlaybackGeneration = session.playbackGeneration();
            auto* playback = devices.getCurrentAudioDevice();
            inputCatalog = captureDevices.scan(playback);
            if (retry)
            {
                const auto& currentProject = session.arrangement();
                captureDevices.inspectAsioInputs(inputCatalog, appPreferences.enabledInputs, playback, &currentProject);
            }
            updateControls();
        }
    }
    if ((!midiEnabled.empty() || appPreferences.surface.output.isNotEmpty()) && now - lastMidiScan >= 1500)
    {
        lastMidiScan = now;
        auto found = juce::MidiInput::getAvailableDevices();
        if (found != midiCatalog)
        {
            for (const auto& id : midiEnabled)
                if (std::none_of(found.begin(), found.end(), [&](const juce::MidiDeviceInfo& info) { return info.identifier == id; }))
                    devices.setMidiInputDeviceEnabled(id, false);
            midiCatalog = std::move(found);
            updateControls();
        }
        refreshSurfaceOutput();
    }
    if (!takeFinishThread.joinable() && session.hasRecording() && !session.isRecording())
        finishTake();
    if (session.isRecording())
        record.setTooltip(tr("End Take") + "\n" + tr("Recording time remaining") + "  " +
                          TransportClock::timeAt(session.recordingTimeRemaining()));
    const auto midiCaptureFull = session.hasMidiRecordingOverflow();
    if (std::exchange(showedMidiCaptureFull, midiCaptureFull) != midiCaptureFull && midiCaptureFull)
        setStatus("A MIDI track reached the recording limit. Further events on that track will be omitted.");
    if (!assistantQueue.empty() && !activeAssistant)
        startNextAssistantEdit();
    Session::RecordingPreviews recordingPreviews;
    const auto levels = session.publishedMeterLevels(&recordingPreviews);
    const auto recordingLayoutChanged = timeline.setRecordingPreviews(recordingPreviews);
    if (inlineTakeAudition && !session.isPlaying()) endInlineTakeAudition();
    const auto position = session.position();
    const auto remaining = session.countInBeats();
    // Only animation runs at display cadence. Keep device polling, meters and
    // analyzer scheduling on the regular timer. Fall back when vblank stalls.
    const auto animating = session.isPlaying() && isShowing() && !projectOpenJob;
    if (!animating) playbackFrames.reset();
    if (animating && !playbackFrames)
    {
        lastPlaybackFrameMs = 0;
        playbackFrames.emplace(this, [this](double) {
            if (editorClosing || projectOpenJob || !session.isPlaying() || !isShowing()) return;
            const auto tick = juce::Time::getMillisecondCounterHiRes();
            if (tick - lastPlaybackFrameMs < 8.0) return;
            lastPlaybackFrameMs = tick;
            refreshPlayhead(session.position(), session.countInBeats());
        });
    }
    if (!animating || juce::Time::getMillisecondCounterHiRes() - lastPlaybackFrameMs > 45.0)
        refreshPlayhead(position, remaining);
    if (muse.isVisible()) updateMusePlayback(position);
    const auto activeMeter = bar.timing().atTime(position).meter.text();
    if (meterMenu.getButtonText() != activeMeter) meterMenu.setButtonText(activeMeter);
    play.setActive(session.isPlaying() && !session.hasRecording());
    if (lastCountIn > 0 && remaining == 0 && session.isRecording())
        setStatus(session.isLoopOverdubbing() ? "Overdubbing the loop. Press Stop to keep the layers."
                                        : "Recording armed tracks. Press Stop or End Take to keep them.");
    lastCountIn = remaining;
    if (recordingLayoutChanged || (session.hasRecording() && position > lastTimelineEnd))
    {
        fitTimeline();
        lastTimelineEnd = position + 2;
    }
    if (session.isPlaying() || wasPlaying)
        followPlayhead();
    wasPlaying = session.isPlaying();
    if (guitarHarmonyWindow && guitarHarmonyWindow->isShowing())
        updateGuitarHarmony();
    updateSurfaceFeedback();
    tunerButton.setToggleState(checkedCommand(viewTuner), juce::dontSendNotification);
    autoLooperButton.setToggleState(checkedCommand(viewAutoLooper), juce::dontSendNotification);
    if (autoLooperWindow) updateAutoLooper();
    if (mixerView.isVisible())
        mixerView.updateMeters(levels);
    if (consoleIsOpen(consoleWindow)) updateConsoleMeters(levels);
    if (levelMeterWindow && levelMeterWindow->isVisible())
        static_cast<LevelMetersView*>(levelMeterWindow->getContentComponent())->updateLevels(levels);
    if (signalPathWindow && signalPathWindow->isVisible() && now - lastSignalPathRefresh >= 500)
    {
        lastSignalPathRefresh = now;
        updateSignalPath();
    }
    if (tunerTrack)
    {
        if (!tunerWindow->isVisible())
        {
            tunerTrack.reset();
            updateMonitoring(session.arrangement());
        }
        else if (++tunerTicks >= 2)
        {
            tunerTicks = 0;
            static_cast<TunerView*>(tunerWindow->getContentComponent())->update(
                tunerSource, session.tunerSnapshot());
        }
    }
    for (size_t i = 0; i < trackHeaders.size() && i < levels.tracks.size(); ++i)
        if (auto& row = *trackHeaders[i]; row.isVisible() && row.getParentComponent() &&
            row.getBounds().intersects(row.getParentComponent()->getLocalBounds()))
            row.showLevels(levels.tracks[i]);
    if (settingsWindow != nullptr && settingsWindow->isVisible())
        if (auto* settings = dynamic_cast<TrackSettings*>(settingsWindow->getContentComponent()))
            settings->updateMeter(levels);
    if (recordReadyWindow && recordReadyWindow->isVisible())
        static_cast<RecordReadyView*>(recordReadyWindow->getContentComponent())->updateMeter(levels);
    masterHeader.showLevels(levels.master);
    refreshDeviceDock();
    const auto pluginChanges = session.pluginChanges();
    masterOutput.refresh(session, pluginChanges);
    if (pluginChanges != shownPluginChanges)
    {
        if (effectsRack.isVisible()) effectsRack.refreshValues();
        refreshDirty();
    }
    finishRecoverySave();
    updateRecovery();
}

void Editor::updatePerformance()
{
   #if JUCE_WINDOWS
    if (!appPreferences.showPerformanceStats)
        return;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (lastPerformanceAt != 0 && now - lastPerformanceAt < 1000)
        return;

    const auto process = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    juce::String memory = "MEM --";
    if (GetProcessMemoryInfo(process, &counters, sizeof(counters)))
        memory = "MEM " + juce::String(static_cast<juce::int64>((counters.WorkingSetSize + 524288u) / 1048576u)) + " MiB";

    FILETIME created{}, exited{}, kernel{}, user{};
    juce::String cpu = "CPU --";
    if (GetProcessTimes(process, &created, &exited, &kernel, &user))
    {
        const auto ticks = [](FILETIME time) {
            return (static_cast<uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
        };
        const auto total = ticks(kernel) + ticks(user);
        if (lastCpuTicks != 0 && total >= lastCpuTicks)
        {
            const auto milliseconds = static_cast<double>(total - lastCpuTicks) / 10000.0;
            const auto capacity = (now - lastPerformanceAt) * std::max(1, juce::SystemStats::getNumCpus());
            cpu = "CPU " + juce::String(juce::jlimit(0.0, 100.0, 100.0 * milliseconds / capacity), 1) + "%";
        }
        lastCpuTicks = total;
    }
    else
        lastCpuTicks = 0;
    lastPerformanceAt = now;
    performance.setText(memory + "   " + cpu, juce::dontSendNotification);
   #endif
}
}
