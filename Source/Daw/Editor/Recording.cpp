#include "Editor.h"

namespace studio::app
{
void Editor::toggleRecording(bool liveLoop, bool asTake)
{
    if (takeFinishThread.joinable()) return;
    if (session.hasRecording())
    {
        stopTake();
        return;
    }
    endInlineTakeAudition();
    const auto project = session.arrangement();
    if (const auto problem = recordingProblem(project); problem.isNotEmpty())
    {
        showProjectFailure("Recording", problem);
        return;
    }
    TimeRange overdub;
    if (liveLoop)
    {
        const auto timing = project.timing();
        const auto first = project.range.valid() ? project.range.start : session.position();
        const auto firstBar = std::floor(timing.barAtTime(first) + 1e-8);
        const auto lastBar = project.range.valid() ? std::ceil(timing.barAtTime(project.range.end) - 1e-8) : firstBar + 1;
        overdub.start = timing.timeAtBar(firstBar);
        overdub.end = timing.timeAtBar(lastBar);
    }
    std::set<int> destinations;
    std::vector<RecordRoute> midiRoutes, internalRoutes;
    for (size_t i = 0; i < project.tracks.size(); ++i)
        if (const auto& track = project.tracks[i]; armed.contains(track.id) && !track.isGroup)
        {
            if (track.hasInternalInput())
            {
                RecordRoute route;
                route.track = static_cast<int>(i);
                route.stereo = track.stereoInput;
                route.internalSource = track.internalInputSource;
                route.monitorAudible = false;
                internalRoutes.push_back(route);
            }
            else if (!track.isMidi)
                destinations.insert(static_cast<int>(i));
            else
            {
                RecordRoute route{static_cast<int>(i), 0, {}, true};
                route.computerMidi = usesComputerMidi(project.tracks, track);
                midiRoutes.push_back(route);
            }
        }
    if (liveLoop && !internalRoutes.empty())
        return setStatus("Use ordinary or loop take recording for internal inputs.");
    if (session.isPlaying())
        session.togglePlayback();
    if (tunerTrack)
    {
        tunerWindow->setVisible(false);
        tunerTrack.reset();
    }
    std::vector<RecordRoute> routes;
    const auto recordingRate = session.audioRates().recording;
    if (const auto error = openCapture(project, destinations, routes); error.isNotEmpty())
    {
        inputCatalog = captureDevices.scan(devices.getCurrentAudioDevice());
        updateControls();
        showProjectFailure("Recording", error);
        return;
    }
    auto monitored = routes;
    for (auto& route : monitored)
    {
        const auto& track = project.tracks[static_cast<size_t>(route.track)];
        route.monitorAudible = track.monitor && !RecordingDevices::isLoopback(track.inputDevice);
    }
    session.setMonitoring(std::move(monitored));
    routes.insert(routes.end(), internalRoutes.begin(), internalRoutes.end());
    routes.insert(routes.end(), midiRoutes.begin(), midiRoutes.end());
    const auto countIn = countInButton.getToggleState() ? countInBars : 0;
    if (const auto error = session.record(routes, countIn, overdub, asTake); error.isNotEmpty())
    {
        stopMonitoring();
        updateMonitoring(project);
        showProjectFailure("Recording", error);
        return;
    }
    juce::StringArray conversions;
    for (const auto& route : routes)
        if (route.input && route.input->sampleRate() > 0 && route.input->sampleRate() != recordingRate)
            conversions.addIfNotAlreadyThere(ProjectAudioRates::label(route.input->sampleRate()));
    clearAudition();
    lastTimelineEnd = 0;
    const juce::String status = liveLoop ? (countIn > 0 ? "Count-in for live looper." : "Overdubbing the loop. Press Stop to keep the layers.") :
              bar.looping && bar.range.valid() ? "Recording loop passes into take lanes." :
              bar.punching && bar.range.valid() ? "Recording inside the punch range." :
              countIn > 0 ? "Count-in. Recording starts at the playhead."
                          : "Recording armed tracks. Press Stop or End Take to keep them.";
    setStatus(conversions.isEmpty() ? tr(status) : tr(status) + " " +
              trf("Input at {0} will be saved at {1}.", {conversions.joinIntoString(", "), ProjectAudioRates::label(recordingRate)}));
    updateControls();
}

void Editor::retryTake()
{
    if (retryPosition) return;
    retryPosition = session.requestRetryTake();
    if (retryPosition) setStatus("Keeping the take and preparing to retry...");
}

void Editor::stopTake()
{
    retryPosition.reset();
    session.requestRecordingStop();
    setStatus("Finishing the recorded takes...");
}

void Editor::finishTakeInBackground(std::thread& worker, Session& source, std::function<void(FinishedTake)> complete)
{
    const auto finish = [](Session& target) {
        FinishedTake take;
        take.error = target.finishRecording(take.tracks, &take.report);
        return take;
    };
    try
    {
        worker = std::thread([&source, finish, complete] {
            FinishedTake take;
            try { take = finish(source); }
            catch (const std::exception&) { take.error = "Could not finalize the recording."; }
            juce::MessageManager::callAsync([complete, take = std::move(take)]() mutable { complete(std::move(take)); });
        });
    }
    catch (const std::system_error&)
    {
        complete(finish(source));
    }
}

void Editor::finishTake()
{
    const auto retry = std::exchange(retryPosition, {});
    const auto previewLayoutChanged = timeline.setRecordingPreviews({});
    const auto overdubbing = session.isLoopOverdubbing();
    const auto midiCaptureFull = session.hasMidiRecordingOverflow();
    setStatus("Finishing the recorded takes...");
    finishTakeInBackground(takeFinishThread, session,
        [safe = juce::Component::SafePointer<Editor>(this), retry, previewLayoutChanged, overdubbing, midiCaptureFull](FinishedTake take) {
            if (!safe || safe->editorClosing) return;
            if (safe->takeFinishThread.joinable()) safe->takeFinishThread.join();
            safe->applyFinishedTake(take, retry, previewLayoutChanged, overdubbing, midiCaptureFull);
        });
}

void Editor::applyFinishedTake(const FinishedTake& take, std::optional<double> retry, bool previewLayoutChanged,
                       bool overdubbing, bool midiCaptureFull)
{
    const auto& [error, tracks, report] = take;
    monitorPlan.clear();
    juce::String interruption;
    switch (report.end)
    {
        case Session::RecordingEnd::normal: break;
        case Session::RecordingEnd::capacity: interruption = tr("Recording reached its time, disk space, or memory limit."); break;
        case Session::RecordingEnd::deviceLost: interruption = tr("Recording stopped because an audio device became unavailable."); break;
        case Session::RecordingEnd::diskSlow: interruption = tr("Recording stopped because disk writing could not keep up."); break;
    }
    if (report.missingFrames > 0)
    {
        if (interruption.isNotEmpty()) interruption += " ";
        interruption += tr("Missed audio frames") + "  " + juce::String(report.missingFrames);
    }
    if (error.isNotEmpty())
    {
        if (previewLayoutChanged) fitTimeline();
        showProjectFailure("Recording", interruption.isEmpty() ? error : interruption + " " + tr(error));
    }
    else if (!tracks.empty())
    {
        const auto project = session.arrangement();
        const auto index = tracks.back();
        const auto& track = project.tracks[static_cast<size_t>(index)];
        const auto capturedMidi = std::find_if(project.midiClips.rbegin(), project.midiClips.rend(),
                                              [&](const MidiClip& clip) { return clip.track == track.id; });
        for (const auto row : tracks) timeline.revealTakes(row);
        if (track.isMidi && capturedMidi != project.midiClips.rend())
            timeline.selectMidi(capturedMidi->id, index);
        else
            timeline.select(static_cast<int>(project.clips.size()) - 1, index);
        fitTimeline();
        refreshDirty();
        setStatus(overdubbing ? tr("Kept the loop passes as layered clips.") :
            tracks.size() == 1 ? tr("Recorded 1 track.") : trf("Recorded {0} tracks.", {juce::String(tracks.size())}));
        if (appPreferences.saveAfterTake)
        {
            if (projectFile != juce::File{} || writingProject)
            {
                saveAfterPendingWrite = true;
                saveCompletedTake();
            }
            else updateRecovery(true);
        }
    }
    if (error.isEmpty() && (report.midiClipsOmitted || interruption.isNotEmpty() || midiCaptureFull))
    {
        juce::StringArray details;
        if (interruption.isNotEmpty()) details.add(interruption);
        if (report.midiClipsOmitted)
            details.add(tr("Kept the available takes. Some MIDI clips could not be added."));
        else if (!tracks.empty() && !midiCaptureFull)
            details.add(tr("The available takes were kept."));
        if (midiCaptureFull)
            details.add(tr("Kept the recorded takes. A MIDI track reached the recording limit and omitted later events."));
        details.add(tr("Review the take and record any missing parts again."));
        showProjectFailure("Recording", details.joinIntoString("\n"), !tracks.empty());
    }
    showRecoveredAudio(report);
    updateControls();
    saveCompletedTake();
    if (std::exchange(quitAfterTake, false))
        requestQuit();
    else if (retry && error.isEmpty() && interruption.isEmpty() && !midiCaptureFull && !report.midiClipsOmitted)
    {
        seekPlayhead(*retry, true);
        toggleRecording(false, true);
    }
}
}
