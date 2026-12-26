#include "Editor.h"
#include "../Application/AlertStyle.h"
#include "../LevelMetersView.h"
#include "../SceneLauncherView.h"
#include "../SongSectionsView.h"

namespace studio::app
{
void Editor::syncMasterView()
{
    if (masterOutput.getParentComponent() == &timeline)
    {
        masterOutput.setBounds(viewport.getViewPositionX(), timeline.masterRowTop(), viewport.getViewWidth(), shownMasterHeight);
        if (showMasterAnalysis)
            ensureAnalysisLane(juce::Uuid::null()).plot.setBounds(masterOutput.getBounds().translated(0, masterOutput.getHeight())
                .withHeight(shownMasterAnalysisHeight));
    }
    layoutMasterAutomation();
    masterOutput.setTimeline(timeline.pixelsPerSecond, viewport.getViewPositionX(), viewport.getViewWidth(), bar.timing(),
                             appPreferences.gridOverTracks);
}

int Editor::effectsRackChannel() const
{
    return !masterSelected && juce::isPositiveAndBelow(timeline.selectedTrack, timeline.trackCount())
        ? timeline.selectedTrack : -1;
}

const Track& Editor::rackTrack(const Arrangement& project) const
{
    const auto index = effectsRackChannel();
    return juce::isPositiveAndBelow(index, project.tracks.size()) ? project.tracks[static_cast<size_t>(index)] : project.master;
}

void Editor::updateEffectsRack(const Arrangement& project)
{
    if (!effectsRack.isVisible()) return;
    const auto& track = rackTrack(project);
    effectsRack.update(track, !track.frozen && track.editLock == EditLock::none &&
                              !session.hasRecording() && !settingsWindow && !projectOpenJob);
    effectsRack.macros.setEnabled(effectsRackChannel() >= 0 && enabledCommand(trackHostMacros));
    effectsRack.modulation.setEnabled(enabledCommand(trackHostModulation));
}

void Editor::updateControls()
{
   #if defined(UDAW_ENABLE_TESTS)
    ++controlRefreshCount;
   #endif
    const auto project = session.arrangement();
    refreshPinnedTracks(project);
    HostedPluginWindow::closeMissing(*getTopLevelComponent(), project);
    updateEffectsRack(project);
    museTimelineChords = project.chords;
    if (muse.isVisible()) muse.updateSources(project);
    if (arrangementNavigator.isVisible() || songOverview.isVisible()) updateNavigator(project);
    const auto taking = session.hasRecording();
    trackQuickActions[newFolderAction].setEnabled(enabledCommand(trackCreateFolder));
    trackQuickActions[smallerAction].setEnabled(!taking);
    trackQuickActions[largerAction].setEnabled(!taking);
    trackQuickActions[showRowsAction].setEnabled(timeline.hasHiddenTracks());
    trackQuickActions[chordsAction].setToggleState(chordLane.isVisible(), juce::dontSendNotification);
    trackQuickActions[overridesAction].setToggleState(overrideLane.isVisible(), juce::dontSendNotification);
    if (sectionsWindow && sectionsWindow->isVisible())
        if (auto* view = dynamic_cast<SongSectionsView*>(sectionsWindow->getContentComponent())) view->update(project);
    refreshClipLauncher(project);
    if (sceneWindow && sceneWindow->isVisible())
        if (auto* view = dynamic_cast<SceneLauncherView*>(sceneWindow->getContentComponent())) view->update(project);
    newProjectButton.setVisible(projectFile == juce::File{} && project.tracks.empty());
    saveButton.setEnabled(!taking && !writingProject);
    play.setEnabled((!project.clips.empty() || !project.midiClips.empty() || (session.loopEnabled() && project.range.valid())) &&
                    !taking && devices.getCurrentAudioDevice() != nullptr);
    back.setEnabled(!taking);
    forward.setEnabled(!taking);
    countInButton.setEnabled(!taking);
    countInMenu.setEnabled(!taking);
    meterMenu.setEnabled(!taking);
    snapButton.setEnabled(!taking);
    tunerButton.setEnabled(!taking);
    snapMenu.setEnabled(!taking);
    clock.setTempoEnabled(!taking);
    songTimeBar.setEnabled(!taking);
    bar.bpm = project.bpm;
    bar.signature = project.signature;
    bar.tempoChanges = project.tempoChanges;
    if (overrideLane.isVisible())
        overrideLane.update(project.timing(), timeline.pixelsPerSecond, viewport.getViewPositionX());
    pianoRoll.setTimeline(project.timing(), timeline.pixelsPerSecond);
    syncMasterView();
    const auto liveRange = session.activeLooperRange();
    bar.range = liveRange.valid() ? liveRange : project.range;
    bar.markers = project.markers;
    bar.markerRevision = project.revision;
    bar.editRuler = !taking;
    if (chordLane.isVisible())
        chordLane.update(project, timeline.pixelsPerSecond, viewport.getViewPositionX());
    bar.looping = liveRange.valid() || session.loopEnabled();
    bar.punching = session.punchEnabled();
    if (timeline.gridOverTracks != appPreferences.gridOverTracks)
    {
        timeline.gridOverTracks = appPreferences.gridOverTracks;
        timeline.repaint();
    }
    updateSnap();
    syncMasterView();
    bar.showTime = appPreferences.showTimeInBars;
    meterMenu.setButtonText(bar.timing().atTime(session.position()).meter.text());
    bar.repaint();
    clock.update(session.position(), bar.timing(), session.countInBeats());
    masterHeader.updateMaster(project.master, taking, masterSelected);
    masterOutput.setColourPreset(project.master.colourPreset);
    if (equalizerWindow != nullptr && equalizerTrack)
    {
        const auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
                                        [this](const Track& value) { return value.id == *equalizerTrack; });
        if (track != project.tracks.end())
            static_cast<EqualizerView*>(equalizerWindow->getContentComponent())->update(track->name + " EQ", track->mix, !taking && !track->frozen);
        else
            equalizerWindow->exitModalState(0);
    }
    syncHeaders(project, taking);
    updateMixer(project, taking);
    if (levelMeterWindow && levelMeterWindow->isVisible())
        static_cast<LevelMetersView*>(levelMeterWindow->getContentComponent())->updateTracks(project);
    updateMonitoring(project);
    updateMidiRouting(project);
    const auto recordProblem = taking ? juce::String{} : recordingProblem(project);
    record.setEnabled(recordProblem.isEmpty());
    record.setActive(taking);
    record.setTooltip(taking ? shortcutTooltip("End Take", transportRecord) :
        recordProblem.isEmpty() ? shortcutTooltip("Record armed tracks", transportRecord) : recordProblem);
    syncPianoRoll(project, taking);
    updateAssistant(project, taking);
    projectHistory.setTaking(taking);
    refreshEditHistory();
}

void Editor::setStatus(const juce::String& message)
{
    toast.show(tr(message), appPreferences.notificationPosition != AppPreferences::NotificationPosition::off);
    toast.toFront(false);
    layoutToast();
}

void Editor::showProjectFailure(const juce::String& title, const juce::String& message, bool offerSaveAs)
{
    if (editorClosing) return;
    auto* dialog = new juce::AlertWindow(tr(title), tr(message), juce::MessageBoxIconType::WarningIcon, this);
    if (offerSaveAs && !session.hasRecording() && !writingProject)
        dialog->addButton(tr("Save As..."), 1);
    dialog->addButton(tr("OK"), 0, juce::KeyPress(juce::KeyPress::returnKey), juce::KeyPress(juce::KeyPress::escapeKey));
    layoutAlertButtons(*dialog);
    ++recordingRecoveryDialogs;
    dialog->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe = juce::Component::SafePointer<Editor>(this)](int result) {
            if (!safe || safe->editorClosing) return;
            --safe->recordingRecoveryDialogs;
            if (result == 1)
            {
                safe->quitAfterRecordingRecovery = false;
                safe->saveProject({}, true);
            }
            else if (safe->recordingRecoveryDialogs == 0 && std::exchange(safe->quitAfterRecordingRecovery, false))
                safe->requestQuit();
        }), true);
}

juce::String Editor::savedFileMessage(const juce::String& name)
{
    return trf(juce::String::fromUTF8("Saved \xe2\x80\x9c{0}\xe2\x80\x9d"), {name});
}

void Editor::showFileSaved(const juce::String& message, const juce::File& file, bool isProject)
{
    using Position = AppPreferences::NotificationPosition;
    if (appPreferences.notificationPosition == Position::off) return;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    fileToast.showFile(message, file, [safe, file] {
        auto* editor = safe.getComponent();
        if (!editor) return;
        if (!file.exists())
            editor->setStatus(trf("Could not find {0}.", {file.getFileName()}));
        else
            file.revealToUser();
    }, [safe, file, isProject] {
        auto* editor = safe.getComponent();
        if (!editor) return;
        if (isProject && file.existsAsFile())
        {
            if (file == editor->projectFile)
                editor->getTopLevelComponent()->toFront(true);
            else
                editor->requestOpenProject(file);
        }
        else if (!file.exists() || !file.startAsProcess())
            editor->setStatus(trf("Could not open {0}.", {file.getFileName()}));
    });
    fileToast.toFront(false);
    layoutToast();
}

void Editor::layoutToast()
{
    if (auto* progress = findChildWithID("stem-install-progress"))
    {
        auto bounds = getLocalBounds().reduced(leftPanelPadding);
        if (!appPreferences.transportAtBottom) bounds.setTop(transportEdge + leftPanelPadding);
        auto row = bounds.removeFromTop(settingsFooterHeight);
        if (!notificationArea.isEmpty() && row.intersects(notificationArea))
            row.setY(notificationArea.getBottom() + leftPanelPadding);
        progress->setBounds(row.removeFromRight(360));
    }
    using Position = AppPreferences::NotificationPosition;
    const auto position = appPreferences.notificationPosition;
    if (position == Position::off)
    {
        toast.hide();
        fileToast.hide();
        return;
    }
    if (notificationArea.isEmpty())
    {
        fileToast.setBounds(juce::Rectangle<int>{});
        toast.setBounds(juce::Rectangle<int>{});
        return;
    }
    const bool bothVisible = fileToast.isVisible() && toast.isVisible();
    const int gap = bothVisible ? leftPanelPadding : 0;
    const int maxWidth = bothVisible ? (notificationArea.getWidth() - gap) / 2 : notificationArea.getWidth();
    const int fileWidth = fileToast.isVisible() ? fileToast.fitMessage(maxWidth).x : 0;
    const int statusWidth = toast.isVisible() ? toast.fitMessage(maxWidth).x : 0;
    auto row = notificationArea.withSizeKeepingCentre(fileWidth + gap + statusWidth, StatusToast::height);
    if (fileToast.isVisible()) fileToast.setBounds(row.removeFromLeft(fileWidth));
    if (toast.isVisible()) toast.setBounds(row.removeFromRight(statusWidth));
}
}
