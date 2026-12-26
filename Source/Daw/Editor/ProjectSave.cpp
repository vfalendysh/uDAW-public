#include "Editor.h"
#include "../Application/AlertStyle.h"
#include "../../Shared/UserWorkspace.h"
#include "EditorProjectJobs.h"
#include "../Application/AppHelpers.h"
#include "../ProjectFiles.h"
#include "../Project/ProjectInternal.h"
#include "../ProjectFolderSaveView.h"
#include "../ProjectSaveJob.h"
#include <algorithm>
#include <set>

namespace studio::app
{
namespace
{
juce::StringArray savedInlineOrder(const Track& track, const juce::StringArray& order)
{
    // Hidden lanes still belong to their slot. Removed slots and parameters cannot
    // be restored and would eventually exceed the per-track project limit.
    std::set<juce::String> retained;
    for (int insert = -1; insert < static_cast<int>(track.plugins.size()); ++insert)
        if (const auto* slot = pluginAutomationSlot(track, insert))
        {
            const auto key = slot->id.isNull() ? juce::String(insert) : slot->id.toString();
            for (const auto& lane : slot->timelineLanes)
                retained.insert("plugin:" + key + ":" + lane.id);
        }
    juce::StringArray result;
    for (const auto& lane : order)
        if (!lane.startsWith("plugin:") || retained.contains(lane)) result.add(lane);
    return result;
}

bool saveMayInterruptPlayback(const Arrangement& project)
{
    const auto exclusive = [](const PluginSlot& slot) {
        return slot.live && slot.live->requiresExclusiveStateCapture();
    };
    const auto affected = [&](const Track& channel) {
        return (channel.instrument && exclusive(*channel.instrument)) ||
               std::any_of(channel.plugins.begin(), channel.plugins.end(), exclusive);
    };
    // History-only devices no longer process the live signal.
    return affected(project.master) || std::any_of(project.tracks.begin(), project.tracks.end(), affected);
}
}

void Editor::savePortableCopy()
{
    using Browser = juce::FileBrowserComponent;
    const auto parent = userWorkspace::folder(userWorkspace::exports);
    const auto name = juce::File::createLegalFileName(projectDisplayName.isNotEmpty() ? projectDisplayName : "uDAW Project");
    choosePath("Save portable project ZIP", parent.getChildFile(name + ".zip"), "*.zip",
               Browser::saveMode | Browser::canSelectFiles | Browser::warnAboutOverwriting,
               [](Editor& editor, const juce::File& file) {
        if (!editor.enabledCommand(filePortableCopy)) return;
        if (!file.hasFileExtension(".zip"))
        {
            editor.setStatus("Choose a destination with the .zip extension.");
            return;
        }
        editor.beginProjectCopy(editor.projectFile, file, true);
    });
}

void Editor::saveProjectTemplate()
{
    using Browser = juce::FileBrowserComponent;
    const auto parent = userWorkspace::folder(userWorkspace::templates);
    choosePath("Choose or create a folder for the project template", parent, "*", Browser::openMode | Browser::canSelectDirectories,
               [](Editor& editor, const juce::File& folder) {
        if (!editor.enabledCommand(fileSaveTemplate)) return;
        if (projectFiles::hasManifest(folder))
        {
            editor.setStatus("That folder already contains a uDAW project. Choose a different folder.");
            return;
        }
        editor.beginProjectCopy({}, folder.getChildFile(projectFiles::manifest), false);
    });
}

void Editor::beginProjectCopy(const juce::File& source, const juce::File& destination, bool archive,
                              std::function<void(const juce::String&)> complete)
{
    if (exportJob || session.hasRecording())
    {
        const auto error = tr(exportJob ? "Wait for the export to finish." : "Finish recording before duplicating a project.");
        if (complete) complete(error);
        else setStatus(error);
        return;
    }
    const auto failedToStart = [this, complete] {
        if (complete) complete(tr("Could not prepare the portable project."));
        else showProjectFailure("Save Project", "Could not prepare the portable project.");
    };
    try
    {
        // Pin the chooser's overwrite decision before any playback prompt.
        const auto unchanged = archive ? udaw::project::archiveDestinationCheck(destination) : std::function<bool()>{};
        const auto start = [this, source, destination, archive, complete, unchanged](
            std::unique_ptr<ProjectSavePreparation> prepared, CaptureCheck check) {
            if (exportJob)
            {
                if (complete) complete(tr("Wait for the export to finish."));
                else setStatus("Wait for the export to finish.");
                return;
            }
            auto job = std::make_unique<ExportJob>();
            auto& copy = *(job->projectCopy = std::make_unique<ProjectCopy>());
            copy.source = source;
            copy.destination = destination;
            copy.archive = archive;
            copy.complete = complete;
            copy.archiveDestinationUnchanged = unchanged;
            copy.prepared = std::move(prepared);
            copy.captureError = std::move(check);
            if (copy.prepared)
            {
                copy.view = projectView();
                if (!archive && !complete)
                {
                    copy.view.playhead = copy.view.scrollTime = 0;
                    copy.view.loop = copy.view.punch = false;
                }
            }
            job->phase.store(ExportPhase::collecting);
            job->progress.store(-1);
            if (!complete) exportProgress.begin(ExportPhase::collecting);
            exportJob = std::move(job);
        };
        // An unrelated saved project is decoded by the worker without live devices.
        if (complete && source != projectFile) return start({}, {});
        const auto mode = !archive && !complete ? ProjectSaveMode::templateProject : ProjectSaveMode::portable;
        prepareLiveSave(mode, true, [start](ProjectSaveSnapshot snapshot, CaptureCheck check) {
            start(std::make_unique<ProjectSavePreparation>(std::move(snapshot)), std::move(check));
        }, failedToStart, complete);
    }
    catch (const std::exception&) { failedToStart(); }
}

juce::String Editor::ProjectCopy::write(const std::atomic<bool>& cancelled, std::atomic<ExportPhase>& phase)
{
    const auto proceed = [&] { return !cancelled.load(std::memory_order_relaxed); };
    if (!proceed()) return "Export cancelled.";
    ProjectSaveSnapshot snapshot;
    if (prepared) snapshot = std::move(prepared->snapshot);
    else
    {
        PreparedProject project;
        struct Cancelled {};
        try
        {
            const auto progress = [&](ProjectLoadPhase, double) { if (!proceed()) throw Cancelled{}; };
            if (const auto error = Session::prepareProject(source, project, {}, progress); error.isNotEmpty()) return error;
        }
        catch (const Cancelled&)
        {
            return "Export cancelled.";
        }
        view = std::move(project.info.view);
        snapshot = {std::move(project.arrangement), std::move(project.memo), project.rates, std::move(project.metadata),
                    std::move(project.undo), std::move(project.redo)};
    }
    snapshot.continueWriting = proceed;
    if (!archive)
        return Session::savePreparedProject(snapshot, destination, true, view, &historyTrimmed,
            complete ? ProjectSaveMode::portable : ProjectSaveMode::templateProject, source);

    Session::PortableArchive package;
    package.destination = destination;
    if (const auto error = package.collect(snapshot, source, view); error.isNotEmpty()) return error;
    historyTrimmed = package.historyTrimmed;
    phase.store(ExportPhase::archiving, std::memory_order_relaxed);
    // Keep the chooser's guard until the writer has captured its own target.
    // Later polls only read the cancellation flag, never the filesystem.
    bool conflict = false;
    const auto result = package.write([&] {
        if (archiveDestinationUnchanged)
        {
            conflict = !archiveDestinationUnchanged();
            archiveDestinationUnchanged = {};
        }
        return !conflict && proceed();
    });
    if (conflict) return udaw::project::archiveConflict;
    return result;
}

juce::String Editor::projectCopyName() const
{
    return projectDisplayName.isNotEmpty() ? projectDisplayName : juce::String("uDAW Project");
}

void Editor::chooseProjectFolder(const char* title, const juce::String& suggestedName, FileAction save)
{
    if (projectFolderWindow && projectFolderWindow->isVisible())
    {
        projectFolderWindow->toFront(true);
        return;
    }
    const auto parent = projectFile != juce::File{} ? projectFile.getParentDirectory().getParentDirectory()
                                                   : userWorkspace::folder(userWorkspace::projects);
    auto name = juce::File::createLegalFileName(suggestedName).trim().trimCharactersAtEnd(".");
    if (name.isEmpty()) name = "uDAW Project";
    const auto initial = parent.getNonexistentChildFile(name, {}, false);
    auto view = std::make_unique<ProjectFolderSaveView>(title, initial,
        projectFile == juce::File{} ? juce::File{} : projectFile.getParentDirectory());
    view->save = [safe = juce::Component::SafePointer<Editor>(this), opening = projectFile,
                  save = std::move(save)](const juce::File& file) {
        if (auto* editor = safe.getComponent(); editor && editor->projectFile == opening &&
            !editor->writingProject && !editor->projectOpenJob && !editor->session.hasRecording())
            save(*editor, file);
    };
    projectFolderWindow = launchSettingsDialog(std::move(view), *this, tr(title));
}

void Editor::saveProject(EditorAction afterSave, bool saveAs)
{
    if (chooser != nullptr || confirming || writingProject || session.hasRecording())
        return;
    if (!saveAs && projectFile != juce::File{})
    {
        writeProject(projectFile, afterSave);
        return;
    }

    const auto name = saveAs ? projectCopyName() + " - Copy" : projectCopyName();
    chooseProjectFolder(saveAs ? "Save As" : "Save Project",
        name, [afterSave = std::move(afterSave), saveAs](Editor& editor, const juce::File& file) {
            editor.writeProject(file, afterSave, saveAs);
        });
}

ProjectView Editor::projectView(bool includeEditingViews) const
{
    ProjectView view;
    for (size_t i = 0; i < trackHeaders.size(); ++i)
        view.trackHeights.push_back(timeline.targetTrackHeight(static_cast<int>(i)));
    view.masterHeight = masterHeight;
    if (!masterBefore.isNull()) view.masterBefore = masterBefore.toString();
    view.expandedHeight = timeline.expandedHeight;
    view.scrollY = viewport.getViewPositionY();
    view.selectedTrack = timeline.selectedTrack;
    view.selectedClip = timeline.selected;
    view.selectedClips = timeline.selection();
    if (timeline.selectedMidi) view.selectedMidi = timeline.selectedMidi->toString();
    for (const auto& id : timeline.midiSelection()) view.selectedMidiClips.push_back(id.toString());
    view.masterSelected = masterSelected;
    view.zoom = timeline.pixelsPerSecond;
    view.scrollTime = timeline.timeAt(viewport.getViewPositionX());
    view.playhead = session.position();
    view.loop = session.loopEnabled();
    view.punch = session.punchEnabled();
    view.showMixer = mixerOpen;
    view.showDeviceDock = effectsRack.docked();
    view.showMuse = museButton.getToggleState();
    view.museTrack = muse.selectedTrack().isNull() ? juce::String{} : muse.selectedTrack().toString();
    view.museGuitar = muse.showsGuitar();
    view.museWheel = muse.showsWheel();
    view.museLabels = muse.labelMode();
    view.museSourceNotes = muse.highlightsSourceNotes();
    view.museFullChords = muse.usesFullChords();
    view.museChordShapes = muse.prefersChordShapes();
    view.museGuitarPosition = muse.fretPositionIndex();
    view.museTuning = muse.tuningIndex();
    view.museScaleMode = muse.modeIndex();
    view.museIdeas = muse.showsIdeas();
    view.museEasyShapes = muse.usesEasyShapes();
    view.museFollowChords = muse.followsChords();
    view.musePhraseScope = muse.phraseScope();
    view.museMood = muse.ideaMood();
    view.museArpeggio = muse.ideaArpeggio();
    if (!muse.sketch().empty()) view.museSketch = encodeMuseSketch(muse.sketch());
    view.showChords = chordLane.isVisible();
    view.showOverrides = overrideLane.isVisible();
    view.showMasterEq = mixerView.isMasterEqualizerOpen();
    view.showMasterSpectrum = mixerView.isMasterSpectrumEnabled();
    view.showMasterAnalysis = showMasterAnalysis;
    view.analysisPanels.master = analysisMask(juce::Uuid::null());
    view.analysisPanels.masterHeight = masterAnalysisHeight;
    view.analysisPanels.masterPaused = pausedAnalysis.contains(juce::Uuid::null());
    for (const auto& [from, to] : analyzerReferences)
        if ((from.isNull() || trackIndex(from) >= 0) && (to.isNull() || trackIndex(to) >= 0))
            view.analysisPanels.references.emplace_back(from.toString(), to.toString());
    std::vector<juce::Uuid> trackIds;
    trackIds.reserve(timeline.trackCount());
    for (int track = 0; track < timeline.trackCount(); ++track)
    {
        trackIds.push_back(timeline.trackId(track));
        if (timeline.shownAnalysis().contains(timeline.trackId(track)))
            view.trackAnalysis.push_back(timeline.trackId(track).toString());
        if (pausedAnalysis.contains(timeline.trackId(track)))
            view.analysisPanels.pausedTracks.emplace_back(timeline.trackId(track).toString());
        if (const auto mask = analysisMask(timeline.trackId(track)); mask != AnalysisPanelLayout::defaultPanels)
            view.analysisPanels.tracks.emplace_back(timeline.trackId(track).toString(), mask);
        if (const auto height = timeline.analysisHeight(timeline.trackId(track)); height != AnalysisPanelLayout::defaultHeight)
            view.analysisPanels.trackHeights.emplace_back(timeline.trackId(track).toString(), height);
    }
    view.mixerScrollX = mixerView.scrollPosition();
    mixerView.saveLayout(view, trackIds);
    view.showAssistant = assistant.isVisible();
    view.showProjectHistory = projectHistory.isVisible();
    view.showArrangementNavigator = arrangementNavigator.isVisible();
    view.milestoneBase = milestoneBase.isNull() ? juce::String{} : milestoneBase.toString();
    view.snap = snapButton.getToggleState();
    view.snapDivision = snapNote;
    view.relativeClipSnap = timeline.relativeClipSnap;
    view.zeroCrossingSnap = timeline.zeroCrossingSnap;
    view.autoCrossfade = timeline.autoCrossfade;
    view.suspendClipGroups = timeline.suspendClipGroups;
    view.nudgeAmount = nudgeAmount;
    view.follow = followButton.getToggleState();
    view.click = clickButton.getToggleState();
    view.clickSettings = session.getClickSettings();
    view.countIn = countInButton.getToggleState();
    view.countInBars = countInBars;
    view.ripple = static_cast<int>(timeline.ripple);
    view.pianoHeight = timeline.pianoRollHeight();
    view.pianoDivision = pianoRoll.noteDivision();
    if (pianoRollOwner)
    {
        view.pianoTrack = pianoRollOwner->toString();
        view.pianoScroll = pianoRoll.pitchScroll();
        view.pianoDrumGrid = pianoRoll.isDrumGrid();
    }
    if (pianoRollClip) view.pianoClip = pianoRollClip->toString();
    timeline.saveExtraRows(view);
    view.reverseMasterAutomation = reverseMasterAutomation;
    std::optional<Arrangement> laneProject;
    for (const auto& [id, order] : timeline.inlineOrders())
    {
        if (trackIndex(id) < 0) continue;
        if (std::none_of(order.begin(), order.end(), [](const auto& lane) { return lane.startsWith("plugin:"); }))
        {
            view.inlineLaneOrders.emplace(id, order);
            continue;
        }
        if (!laneProject) laneProject.emplace(session.arrangement());
        const auto& tracks = laneProject->tracks;
        const auto owner = std::find_if(tracks.begin(), tracks.end(), [&](const Track& track) { return track.id == id; });
        if (owner == tracks.end()) continue;
        auto saved = savedInlineOrder(*owner, order);
        if (!saved.isEmpty()) view.inlineLaneOrders.emplace(id, std::move(saved));
    }
    for (const auto& id : pinnedTrackIds)
        if (trackIndex(id) >= 0) view.pinnedTracks.push_back(id.toString());
    if (includeEditingViews) view.editingViews = editingViews;
    return view;
}

void Editor::showProjectSaveActivity(bool active)
{
    writingProject = active;
    projectSaveSpinner.setActive(active);
    saveButton.setVisible(!active);
    saveButton.setEnabled(!active && !session.hasRecording());
}

void Editor::writeProject(const juce::File& file, const EditorAction& afterSave, bool saveAs, bool notifyOnSuccess)
{
    if (writingProject) return;
    if (saveAs && projectFile != juce::File{} && file.getParentDirectory() == projectFile.getParentDirectory())
    {
        showProjectFailure("Save Project", "That folder already contains a uDAW project. Choose a different folder.", true);
        return;
    }
    const auto mode = saveAs ? ProjectSaveMode::portable
                             : openedPreviousSave ? ProjectSaveMode::recoverPrevious : ProjectSaveMode::regular;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto failedToStart = [this] {
        showProjectSaveActivity(false);
        quitAfterProjectSave = false;
        updateRecovery(true);
        updateControls();
        refreshDirty();
        showProjectFailure("Save Project", "Could not start the project save.", true);
    };
    const auto start = [this, safe, file, afterSave, saveAs, notifyOnSuccess, mode](ProjectSaveSnapshot snapshot,
                                                                                 CaptureCheck check) {
        if (notifyOnSuccess && !toast.isVisible()) setStatus("Saving project...");
        showProjectSaveActivity(true);
        const auto complete = [safe, afterSave, savedView = editingViewRevision, notifyOnSuccess](ProjectSaveResult result) {
            if (auto* editor = safe.getComponent())
                editor->finishProjectSave(std::move(result), afterSave, savedView, notifyOnSuccess);
        };
        auto save = std::make_shared<ScheduledProjectSave>(std::move(snapshot), ProjectSaveResult{file, projectView()},
            appPreferences.copyAudio, mode, saveAs ? projectFile : juce::File{}, complete,
            [safe] { return safe && !safe->editorClosing; });
        save->captureError = std::move(check);
        juce::Timer::callAfterDelay(1, [save] { save->step(); });
    };
    prepareLiveSave(mode, notifyOnSuccess, start, failedToStart);
}

void Editor::prepareLiveSave(ProjectSaveMode mode, bool warn,
                             std::function<void(ProjectSaveSnapshot, CaptureCheck)> start,
                             std::function<void()> failedToStart,
                             std::function<void(const juce::String&)> cancelled)
{
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto check = [safe](bool paused) -> juce::String {
        if (!safe || safe->editorClosing) return tr("Export cancelled.");
        if (safe->session.hasRecording() || safe->takeFinishThread.joinable())
            return tr("Recording started before the project could be saved. Finish recording and save again.");
        if (paused && safe->session.isPlaying())
            return tr("Playback resumed before the save was complete. Pause playback and save again.");
        return {};
    };
    try
    {
        auto snapshot = session.snapshotForSave(mode);
        // Automatic saves after a take must not prompt, even if transport restarts.
        const auto risky = warn && saveMayInterruptPlayback(snapshot.project);
        if (!risky) return start(std::move(snapshot), {});
        if (!session.isPlaying()) return start(std::move(snapshot), [check] { return check(true); });

        auto prompt = std::make_unique<juce::AlertWindow>(tr("Save During Playback"),
            tr("Saving while playing may briefly bypass effects or silence instruments. Pause playback to avoid this."),
            juce::MessageBoxIconType::WarningIcon, this);
        prompt->addButton(tr("Pause and Save"), 1, juce::KeyPress(juce::KeyPress::returnKey));
        prompt->addButton(tr("Save Now"), 2);
        prompt->addButton(tr("Cancel"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
        layoutAlertButtons(*prompt);
        prompt->enterModalState(true, juce::ModalCallbackFunction::create(
            [safe, opening = projectFile, mode, start, failedToStart, cancelled, check](int choice) {
                if (!safe) return;
                safe->confirming = false;
                if ((choice != 1 && choice != 2) || safe->editorClosing || safe->writingProject ||
                    safe->projectFile != opening || safe->projectOpenJob)
                {
                    if (cancelled) cancelled(tr("Export cancelled."));
                    return;
                }
                if (const auto error = check(false); error.isNotEmpty())
                {
                    if (cancelled) cancelled(error);
                    else safe->showProjectFailure("Save Project", error);
                    return;
                }
                try
                {
                    if (choice == 1) safe->session.pausePlayback();
                    // Edits and plug-in changes can finish while this dialog is open.
                    start(safe->session.snapshotForSave(mode), [check, choice] { return check(choice == 1); });
                }
                catch (const std::exception&) { failedToStart(); }
            }), true);
        confirming = true;
        juce::ignoreUnused(prompt.release());
    }
    catch (const std::exception&) { failedToStart(); }
}

bool Editor::saveCompletedTake(const EditorAction& afterSave)
{
    if (!saveAfterPendingWrite || writingProject || projectOpenJob || projectFile == juce::File{}) return false;
    saveAfterPendingWrite = false;
    writeProject(projectFile, afterSave, false, false);
    return true;
}

void Editor::finishProjectSave(ProjectSaveResult result, const EditorAction& afterSave, uint64_t savedView, bool notifyOnSuccess)
{
    showProjectSaveActivity(false);
    if (result.error.isNotEmpty())
    {
        quitAfterProjectSave = false;
        if (std::exchange(saveAfterPendingWrite, false)) updateRecovery(true);
        refreshDirty();
        showProjectFailure("Save Project", result.error, true);
        return;
    }
    const bool newPath = projectFile != result.file;
    projectFile = result.file;
    if (newPath) saveAssistantHistory();
    session.adoptProjectSave(std::move(result.written));
    refreshProjectHistory();
    openedPreviousSave = false;
    timeline.projectAudioFiles = std::move(result.audioPaths);
    savedRevision = result.revision;
    savedSettingsRevision = result.settingsRevision;
    savedPluginChanges = result.plugInChanges;
    savedEditingViewRevision = savedView;
    refreshDirty();
    if (saveButton.getToggleState())
    {
        // An older recovery can carry a stamp for the primary file we just replaced.
        // Preserve it until a new snapshot is durable, even while playback is running.
        recoveredKey = {};
        if (recoveryJob) recoveryJob->superseded = true;
        updateRecovery(true);
    }
    else clearRecovery();
    const auto view = projectView();
    const bool updatedRecent = preferences.rememberProject(projectFile,
        AppPreferences::State::ProjectPanels{view.showMixer, view.showMasterEq}, view);
    if (notifyOnSuccess)
    {
        showFileSaved(savedFileMessage(projectFile.getParentDirectory().getFileName()), projectFile, true);
        if (toast.lastMessage() == tr("Saving project...")) toast.hide();
    }
    juce::StringArray warnings;
    if (result.historyTrimmed) warnings.add(tr("Some older edits were left out to fit the project file limit."));
    if (!updatedRecent) warnings.add(tr("Could not update recent projects."));
    if (!warnings.isEmpty()) setStatus(warnings.joinIntoString(" "));
    if (saveCompletedTake(afterSave)) return;
    if (std::exchange(quitAfterProjectSave, false))
        requestQuit();
    else if (afterSave)
        confirmBeforeReplacing(afterSave);
}

Editor::ReplacementState Editor::replacementState() const
{
    return {session.revision(), session.projectSettingsRevision(), session.pluginChanges(), editingViewRevision};
}

void Editor::confirmBeforeReplacing(EditorAction action)
{
    if (writingProject)
    {
        setStatus("Saving project...");
        return;
    }
    if (takeFinishThread.joinable() || recordingRecoveryDialogs != 0 || confirming || chooser != nullptr)
        return;
    const auto opening = replacementState();
    if (opening == ReplacementState{savedRevision, savedSettingsRevision, savedPluginChanges, savedEditingViewRevision})
    {
        rememberProjectPanels();
        action(*this);
        return;
    }
    confirming = true;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    juce::AlertWindow::showYesNoCancelBox(juce::MessageBoxIconType::WarningIcon,
        tr("Unsaved Changes"), tr("Save your changes before continuing?"), tr("Save"), tr("Discard"), tr("Cancel"), this,
        juce::ModalCallbackFunction::create([safe, opening, action = std::move(action)](int result)
        {
            if (auto* editor = safe.getComponent())
            {
                editor->confirming = false;
                if (result == 1)
                    editor->saveProject(action);
                else if (result == 2)
                {
                    if (editor->replacementState() != opening)
                        return editor->confirmBeforeReplacing(action);
                    editor->rememberProjectPanels();
                    action(*editor);
                }
            }
        }));
}

void Editor::refreshDirty()
{
    const auto name = projectDisplayName.isNotEmpty() ? projectDisplayName : projectFile == juce::File{} ? tr("Untitled project")
        : projectFiles::displayName(projectFile);
    shownPluginChanges = session.pluginChanges();
    const auto dirty = session.revision() != savedRevision || session.projectSettingsRevision() != savedSettingsRevision ||
                       shownPluginChanges != savedPluginChanges || editingViewRevision != savedEditingViewRevision;
    saveButton.setToggleState(dirty, juce::dontSendNotification);
    saveButton.setTooltip(writingProject ? tr("Saving project...") :
        shortcutTooltip(dirty ? "Save unsaved changes" : "Save project", fileSave));
    const auto title = windowTitle(name);
    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>(); window && window->getName() != title)
        window->setName(title);
}
}
