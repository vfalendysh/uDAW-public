#include "Editor.h"
#include "../ProjectExchange.h"
#include "../PluginPreflight.h"
#include "EditorProjectJobs.h"
#include "../Application/AppHelpers.h"
#include "../ProjectFiles.h"

namespace studio::app
{
bool Editor::offerPreviousSave(const juce::File& file, bool startup, const juce::String& error, bool skipPlugins,
                       const ProjectSaveOrigin& failedOrigin)
{
    if (confirming || !Session::previousProjectFile(file).existsAsFile())
        return false;
    confirming = true;
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, tr("Open the previous project save?"),
        error + "\n\n" + tr("Open the previous save and review it. Saving it replaces the damaged project file."),
        tr("Open Previous Save"), tr("Cancel"), this, juce::ModalCallbackFunction::create(
            [safe = juce::Component::SafePointer<Editor>(this), file, startup, skipPlugins, failedOrigin](int result) {
                if (auto* editor = safe.getComponent())
                {
                    editor->confirming = false;
                    if (result != 0)
                        editor->openProject(file, false, {}, true, juce::Uuid::null(), {}, skipPlugins, failedOrigin);
                    if (startup) editor->offerRecovery(true);
                }
            }));
    return true;
}

void Editor::beginProjectOpen(const juce::File& file, bool startup, bool skipPlugins, ProjectLoadingView* splash,
                      std::function<void()> finished, const juce::File& relinkFolder)
{
    if (projectOpenJob) return;
    auto job = std::make_unique<ProjectOpenJob>();
    if (projectExchange::fromFile(file)) job->exchange = currentExchangeOpening();
    else
    {
        computerKeyboard.setTarget(juce::Uuid::null(), {});
        effectsRack.setDeviceEditorsSuspended(true);
    }
    job->opening = replacementState();
    job->file = file;
    job->startup = startup;
    job->skipPlugins = skipPlugins || safeStartup;
    job->splash = splash;
    job->finished = std::move(finished);
    try
    {
        projectOpenThread = std::thread([work = job.get(), relinkFolder] {
            try
            {
                const auto progress = [work](ProjectLoadPhase phase, double fraction) {
                    work->progress.store({phase, static_cast<float>(fraction)}, std::memory_order_relaxed);
                };
                work->error = work->exchange
                    ? Session::prepareTimelineProject(work->file, work->prepared, progress, &work->cancelled)
                    : Session::prepareProject(work->file, work->prepared, relinkFolder, progress);
                if (!work->exchange && work->error.isEmpty() && !work->skipPlugins)
                {
                    const auto warm = [work](const Track& track) {
                        const auto rate = work->prepared.rates.working;
                        if (track.instrument) preflight::warm(*track.instrument, rate, &work->cancelled);
                        for (const auto& slot : track.plugins) preflight::warm(slot, rate, &work->cancelled);
                    };
                    progress(ProjectLoadPhase::plugins, -1);
                    for (const auto& track : work->prepared.arrangement.tracks) warm(track);
                    warm(work->prepared.arrangement.master);
                }
            }
            catch (const std::exception&)
            {
                work->error = "Could not load the project.";
            }
            work->ready.store(true, std::memory_order_release);
        });
    }
    catch (const std::system_error&)
    {
        if (job->exchange)
            reviewProjectExchange(file, std::move(job->prepared), "Could not start the project exchange import.", *job->exchange);
        else
            openProject(file, startup, {}, false, juce::Uuid::null(), relinkFolder, skipPlugins);
        if (job->finished) job->finished();
        return;
    }
    projectOpenJob = std::move(job);
    (splash ? *splash : projectLoading).begin(projectFiles::displayName(file));
    if (!splash) projectLoading.enterModalState(false);
}

void Editor::updateProjectOpen()
{
    auto& view = projectOpenJob->splash ? *projectOpenJob->splash : projectLoading;
    if (!projectOpenJob->ready.load(std::memory_order_acquire))
    {
        const auto progress = projectOpenJob->progress.load(std::memory_order_relaxed);
        view.update(progress.phase, progress.fraction);
        return;
    }
    if (projectOpenThread.joinable()) projectOpenThread.join();
    auto& pending = *projectOpenJob;
    if (pending.creatingPlugins) return;
    if (!pending.exchange && pending.error.isEmpty() && !pending.skipPlugins &&
        pending.opening == replacementState() && !session.hasRecording() && !takeFinishThread.joinable())
    {
        const juce::ScopedValueSetter<bool> guard(pending.creatingPlugins, true);
        const auto& prepared = pending.prepared;
        view.update(ProjectLoadPhase::plugins, static_cast<float>(prepared.nextPluginTrack) /
                    static_cast<float>(prepared.arrangement.tracks.size() + 1));
        if (prepared.nextPluginTrack == 0)
            if (auto* peer = view.getPeer()) peer->performAnyPendingRepaintsNow();
        if (!Session::advanceProjectPlugins(pending.prepared, 8.0)) return;
    }
    auto job = std::move(projectOpenJob);
    const auto quitting = std::exchange(quitAfterProjectOpen, false);
    const auto hideProgress = [this] {
        projectLoading.exitModalState(0);
        projectLoading.setVisible(false);
    };
    if (job->exchange)
    {
        if (!job->splash) hideProgress();
        if (job->finished) job->finished();
        if (quitting) requestQuit();
        else reviewProjectExchange(job->file, std::move(job->prepared), job->error, *job->exchange);
        return;
    }
    if (job->error.isEmpty())
    {
        if (job->opening != replacementState() || session.hasRecording() || takeFinishThread.joinable())
        {
            // A completed render can edit the old project while the loader is running.
            // Re-read after Save in case the selected file was also the save target.
            if (!job->splash) hideProgress();
            if (job->finished) job->finished();
            updateControls();
            if (quitting) requestQuit();
            else requestOpenProject(job->file, job->skipPlugins);
            return;
        }
        job->error = session.installProject(std::move(job->prepared), job->skipPlugins);
        view.update(ProjectLoadPhase::workspace, -1);
        if (auto* peer = view.getPeer()) peer->performAnyPendingRepaintsNow();
    }
    const auto hideBeforeReport = job->error.isNotEmpty();
    if (!job->splash && hideBeforeReport) hideProgress();
    // A failed load leaves the current project in place. Quit takes precedence over its retry dialogs.
    if (!quitting || job->error.isEmpty())
        finishOpenProject(job->file, job->startup, {}, false, juce::Uuid::null(), {}, job->skipPlugins,
                          job->prepared.info, job->error);
    else
        setStatus(tr(job->error));
    if (!job->splash && !hideBeforeReport) hideProgress();
    if (job->finished) job->finished();
    if (quitting) requestQuit();
}

bool Editor::openProject(const juce::File& file, bool startup, std::optional<RecoverySnapshot> recovery, bool previous,
                 const juce::Uuid& milestone, const juce::File& relinkFolder,
                 bool skipPlugins, std::optional<ProjectSaveOrigin> previousOrigin)
{
    if (projectExchange::fromFile(file))
    {
        const auto opening = currentExchangeOpening();
        PreparedProject prepared;
        const auto error = Session::prepareTimelineProject(file, prepared);
        return reviewProjectExchange(file, std::move(prepared), error, opening);
    }
    computerKeyboard.releaseAll();
    const auto restoringMilestone = !milestone.isNull();
    skipPlugins = skipPlugins || safeStartup || (restoringMilestone && openedWithoutPlugins);
    const auto manifest = previous ? Session::previousProjectFile(file) : file;
    ProjectLoadInfo info;
    auto error = restoringMilestone ? session.openMilestone(file, milestone, &info, relinkFolder, skipPlugins)
                                     : session.openProject(manifest, &info, relinkFolder, skipPlugins,
                                         previousOrigin ? &*previousOrigin : nullptr);
    if (recovery && error.isNotEmpty() && info.missingAudio == juce::File{} &&
        Session::previousProjectFile(file).existsAsFile())
    {
        ProjectLoadInfo backupInfo;
        const auto backupError = session.openProject(Session::previousProjectFile(file), &backupInfo, relinkFolder, skipPlugins);
        if (backupError.isEmpty() || backupInfo.missingAudio != juce::File{})
        {
            info = std::move(backupInfo);
            error = backupError;
            previous = true;
        }
    }
    return finishOpenProject(file, startup, std::move(recovery), previous, milestone, relinkFolder, skipPlugins, info, error,
                             std::move(previousOrigin));
}

bool Editor::finishOpenProject(const juce::File& file, bool startup, std::optional<RecoverySnapshot> recovery, bool previous,
                       const juce::Uuid& milestone, const juce::File& relinkFolder, bool skipPlugins,
                       ProjectLoadInfo& info, const juce::String& error, std::optional<ProjectSaveOrigin> previousOrigin)
{
    const auto restoringMilestone = !milestone.isNull();
    const bool recovering = recovery.has_value();
    const auto imported = projectExchange::fromFile(file).has_value();
    if (error.isNotEmpty())
    {
        if (imported)
        {
            showExchangeReport("Project exchange import failed", error, {}, true);
            return false;
        }
        setStatus(startup ? trf("Could not reopen {0}. {1}", {file.getParentDirectory().getFileName(), tr(error)}) : tr(error));
        const auto usePrevious = !restoringMilestone && !recovering && !previous;
        if (info.missingAudio != juce::File{} && !confirming && chooser == nullptr)
        {
            const auto cancelled = [file, startup, usePrevious, error, skipPlugins, origin = info.manifestOrigin](Editor& editor) {
                if ((!usePrevious || !editor.offerPreviousSave(file, startup, error, skipPlugins, origin)) && startup)
                    editor.offerRecovery(true);
            };
            confirming = true;
            juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, tr("Locate missing audio?"),
                error + "\n\n" + tr("Choose a folder that contains the missing audio with its original filename.") +
                    "\n" + info.missingAudio.getFileName(),
                tr("Choose Folder"), tr("Cancel"), this, juce::ModalCallbackFunction::create(
                    [safe = juce::Component::SafePointer<Editor>(this), file, startup, previous,
                     milestone, relinkFolder, skipPlugins, cancelled, recovery, previousOrigin](int result) {
                        if (auto* editor = safe.getComponent())
                        {
                            editor->confirming = false;
                            if (result == 0)
                            {
                                cancelled(*editor);
                                return;
                            }
                            using Browser = juce::FileBrowserComponent;
                            editor->choosePath("Locate missing project audio", relinkFolder.isDirectory() ? relinkFolder : file.getParentDirectory(),
                                {}, Browser::openMode | Browser::canSelectDirectories,
                                [file, startup, previous, milestone, skipPlugins, recovery, previousOrigin]
                                    (Editor& owner, const juce::File& folder) {
                                    if (recovery)
                                        owner.openRecovery(*recovery, folder);
                                    else if (owner.openProject(file, startup, {}, previous, milestone, folder, skipPlugins,
                                                               previousOrigin) && startup)
                                        owner.offerRecovery(true);
                                }, false, cancelled);
                        }
                    }));
            return false;
        }
        if (usePrevious)
            offerPreviousSave(file, startup, error, skipPlugins, info.manifestOrigin);
        return false;
    }
    // The session has installed the replacement. Retire the outgoing owner
    // before the first timer tick can schedule recovery for the new project.
    if (!restoringMilestone)
    {
        clearRecovery(file);
        if (recovering && file != recoveryFile()) claimedRecovery = std::move(recovery);
    }
    finishLayoutAnimation();
    consoleWindow.reset();
    updateConsoleButtons();
    hostMacroWindow.reset();
    stopMonitoring();
    auditionClip = -1;
    auditionMidiClip.reset();
    songTimeRevision.reset();
    recoverySaveRequested = false;
    projectFile = imported ? juce::File{} : recovering ? info.recoveryTarget : file;
    assistantHistory.load(assistantHistoryFolder, projectFile);
    resetAssistant(true);
    recoveryFallback = recovering && previous ? file : juce::File{};
    projectDisplayName = info.title;
    openedPreviousSave = previous && !recovering;
    openedWithoutPlugins = skipPlugins;
    timeline.projectAudioFiles = std::move(info.audioFiles);
    masterOutput.clear();
    const auto project = session.arrangement();
    inputCatalog = captureDevices.scan(devices.getCurrentAudioDevice());
    captureDevices.inspectAsioInputs(inputCatalog, appPreferences.enabledInputs, devices.getCurrentAudioDevice(), &project);
    savedRevision = imported || recovering || previous || restoringMilestone || info.relinkedAudio || !info.recoveredDynamicsTracks.isEmpty()
        ? std::numeric_limits<uint64_t>::max() : session.revision();
    savedSettingsRevision = session.projectSettingsRevision();
    savedPluginChanges = session.pluginChanges();
    editingViews = info.view.editingViews;
    savedEditingViewRevision = ++editingViewRevision;
    refreshDirty();
    armed.clear();
    guitarTabLanes.clear();
    timeline.setNotationTracks({}, {});
    inlineDrag.reset();
    closePianoRoll();
    auto view = info.view;
    if (!imported && !recovering && !previous && !restoringMilestone)
    {
        const auto recent = preferences.read();
        if (const auto workspace = recent.projectWorkspaces.find(file); workspace != recent.projectWorkspaces.end())
            view = workspace->second;
        else if (const auto stored = recent.projectPanels.find(file); stored != recent.projectPanels.end())
        {
            view.showMixer = stored->second.mixer;
            view.showMasterEq = stored->second.masterEq;
        }
    }
    mixerView.restoreLayout(view);
    setMixerVisible(view.showMixer);
    setDeviceDockVisible(view.showDeviceDock);
    restoreMuse(project, view);
    mixerView.setMasterEqualizerOpen(view.showMasterEq);
    mixerView.setMasterSpectrumEnabled(view.showMasterSpectrum);
    milestoneBase = restoringMilestone ? milestone : juce::Uuid(info.view.milestoneBase);
    setAssistantVisible(view.showAssistant && !view.showProjectHistory && !restoringMilestone);
    setProjectHistoryVisible(view.showProjectHistory || restoringMilestone);
    arrangementNavigator.setVisible(view.showArrangementNavigator && !assistant.isVisible() && !projectHistory.isVisible());
    chordLane.setVisible(view.showChords);
    overrideLane.setVisible(view.showOverrides);
    restorePinnedTracks(view);
    timeline.restoreRows(project, view);
    timeline.setInlineOrders(view.inlineLaneOrders);
    reverseMasterAutomation = view.reverseMasterAutomation;
    session.syncTrackFolders(timeline.folders());
    restoreAnalysisLanes(view);
    timeline.setPianoRollHeight(view.pianoHeight > 0 ? view.pianoHeight : PianoRoll::height);
    if (view.pianoTrack.isNotEmpty()) pianoRollOwner = juce::Uuid(view.pianoTrack);
    if (view.pianoClip.isNotEmpty()) pianoRollClip = juce::Uuid(view.pianoClip);
    timeline.pixelsPerSecond = std::clamp(view.zoom, Timeline::minimumPixelsPerSecond, Timeline::maximumPixelsPerSecond);
    bar.scale = timeline.pixelsPerSecond;
    constexpr std::array snapDivisions {0, 2, 4, 8, 16};
    snapNote = std::find(snapDivisions.begin(), snapDivisions.end(), view.snapDivision) != snapDivisions.end() ? view.snapDivision : 0;
    timeline.relativeClipSnap = view.relativeClipSnap;
    timeline.zeroCrossingSnap = view.zeroCrossingSnap;
    timeline.autoCrossfade = view.autoCrossfade;
    timeline.suspendClipGroups = view.suspendClipGroups;
    nudgeAmount = juce::jlimit(0, 3, view.nudgeAmount);
    snapButton.setToggleState(view.snap, juce::dontSendNotification);
    followButton.setToggleState(view.follow, juce::dontSendNotification);
    clickButton.setToggleState(view.click, juce::dontSendNotification);
    session.setClick(view.click);
    session.setClickSettings(view.clickSettings);
    countInBars = juce::jlimit(1, 4, view.countInBars);
    updateCountInMenu();
    countInButton.setToggleState(view.countIn, juce::dontSendNotification);
    timeline.ripple = static_cast<RippleMode>(juce::jlimit(0, 2, view.ripple));
    session.setLoopEnabled(view.loop);
    session.setPunchEnabled(view.punch);
    masterHeight = restoredTrackHeight(view.masterHeight, view.usesCompactTrackLayout, true);
    masterBefore = juce::Uuid(view.masterBefore);
    returningMasterView = false;
    const auto selectedClip = juce::isPositiveAndBelow(view.selectedClip, static_cast<int>(project.clips.size())) ? view.selectedClip : -1;
    const auto selectedTrack = selectedClip >= 0 ? project.clips[static_cast<size_t>(selectedClip)].track :
        juce::isPositiveAndBelow(view.selectedTrack, static_cast<int>(project.tracks.size())) ? view.selectedTrack : -1;
    const auto midi = view.selectedMidi.isEmpty() ? std::nullopt : findMidiClip(juce::Uuid(view.selectedMidi));
    const auto midiTrack = midi ? std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const Track& track) { return track.id == midi->track; }) : project.tracks.end();
    if (midiTrack != project.tracks.end())
    {
        std::vector<juce::Uuid> selection;
        for (const auto& stored : view.selectedMidiClips)
        {
            const juce::Uuid id(stored);
            if (id != midi->id && std::find(selection.begin(), selection.end(), id) == selection.end() &&
                std::any_of(project.midiClips.begin(), project.midiClips.end(), [&](const auto& clip) { return clip.id == id; }))
                selection.push_back(id);
        }
        selection.push_back(midi->id);
        std::erase_if(view.selectedClips, [&](int index) {
            return !juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size()));
        });
        if (view.selectedClips.empty())
            timeline.selectMidiMany(std::move(selection), static_cast<int>(midiTrack - project.tracks.begin()));
        else
            timeline.selectClipSets(view.selectedClips, std::move(selection),
                juce::isPositiveAndBelow(view.selectedTrack, static_cast<int>(project.tracks.size())) ? view.selectedTrack : selectedTrack);
    }
    else if (!view.selectedClips.empty())
    {
        std::erase_if(view.selectedClips, [&](int index) {
            return !juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size()));
        });
        timeline.selectMany(view.selectedClips, selectedTrack);
    }
    else
        timeline.select(selectedClip, selectedTrack);
    masterSelected = view.masterSelected && selectedTrack < 0 && !midi;
    updateControls();
    session.seek(juce::jlimit(0.0, Session::maxTime, view.playhead));
    resized();
    pianoRoll.restoreView(view.pianoDivision, view.pianoScroll, view.pianoDrumGrid);
    viewport.setViewPosition(timeline.xAt(juce::jlimit(0.0, Session::maxTime + 65.0, view.scrollTime)),
                             std::max(0, view.scrollY));
    wasPlaying = false;
    timerCallback();
    if (view.mixerScrollX >= 0)
        mixerView.restoreScrollPosition(view.mixerScrollX);
    else
        mixerView.revealMasterEqualizer();
    const auto hasUnloaded = [](const Track& track) {
        return track.mix.effectsEnabled &&
               std::any_of(track.plugins.begin(), track.plugins.end(), [](const PluginSlot& slot) { return !slot.bypassed && !slot.live; });
    };
    const auto unloaded = hasUnloaded(project.master) || std::any_of(project.tracks.begin(), project.tracks.end(), hasUnloaded);
    auto message = trf("Opened {0}", {file.getFullPathName()});
    if (unloaded)
        message += " " + tr("Some inserts are unloaded. Load or bypass them before exporting.");
    juce::StringArray issues;
    for (const auto& track : project.tracks)
        if (const auto problem = assignedInputProblem(track); problem.isNotEmpty())
            issues.add(track.name + " (" + tr(problem) + ")");
    for (const auto& track : project.tracks)
        if (track.instrument && !track.instrument->live)
            message += " " + trf("{0} needs {1}.", {track.name, track.instrument->name});
    if (!issues.isEmpty())
        message = trf("Recording inputs need attention: {0}.", {issues.joinIntoString(", ")}) + " " + message;
    if (info.historyIncomplete)
        message += " " + tr("Some older edits could not be restored.");
    if (info.relinkedAudio)
        message += " " + tr("Audio relinked. Save the project to keep the new paths.");
    if (!info.recoveredDynamicsTracks.isEmpty())
        message += " " + tr("The saved sidechain source is unavailable.") + " " + info.recoveredDynamicsTracks.joinIntoString(", ");
    if (skipPlugins)
        message = tr("Opened without loading plug-ins.") + " " + message;
    if (recovering)
    {
        setStatus(previous ? "Recovered the previous autosave. Save to keep it."
                           : "Recovered unsaved project changes. Save to keep them.");
    }
    else if (previous)
        setStatus("Opened the previous project save. Save to restore it.");
    else if (restoringMilestone)
        setStatus("Milestone restored. Save to make it the working project.");
    else if (imported)
    {
        if (!project.clips.empty() || !project.midiClips.empty()) fitTimeline();
        setStatus("Project exchange imported. Save to create a uDAW project.");
    }
    else
        setStatus(message + (preferences.rememberProject(file) ? juce::String{} : " " + tr("Could not update recent projects.")));
    return true;
}
}
