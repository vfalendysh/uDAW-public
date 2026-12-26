#include "Editor.h"
#include "../ProjectSaveJob.h"
#include "../RecordingEditDialog.h"

namespace studio::app
{
void Editor::refreshProjectHistory()
{
    if (projectHistory.isVisible())
    {
        projectHistory.setMilestones(Session::projectMilestones(projectFile), milestoneBase, projectFile.existsAsFile());
        refreshEditHistory();
    }
}

void Editor::refreshEditHistory()
{
    if (projectHistory.isVisible() && projectHistory.showingEdits())
        if (auto edits = session.editHistorySince(projectHistory.editRevision(), projectHistory.editSettingsRevision()))
            projectHistory.setEdits(std::move(*edits));
}

void Editor::setProjectHistoryVisible(bool open)
{
    if (open)
    {
        setAssistantVisible(false);
        arrangementNavigator.setVisible(false);
    }
    projectHistory.setVisible(open);
    refreshProjectHistory();
}

void Editor::showProjectHistory()
{
    setProjectHistoryVisible(!projectHistory.isVisible());
    resized();
    rememberProjectPanels();
}

void Editor::showSaveMilestone()
{
    if (!projectFile.existsAsFile() || session.hasRecording()) return;
    auto form = std::make_unique<RecordingEditDialog>("Save Milestone", "Save a named snapshot in the project history.",
        "Milestone name", juce::String{}, 120, juce::String{}, "Save", TrackBadge::sample);
    form->addTextField("Note (optional)", 4096);
    form->onSubmit = [safe = juce::Component::SafePointer<Editor>(this), file = projectFile]
        (juce::String name, int, juce::String note) -> juce::String {
            auto* editor = safe.getComponent();
            if (!editor || editor->projectFile != file) return {};
            return editor->saveNamedMilestone(name, note) ? juce::String{} : juce::String{"Could not save the milestone."};
        };
    launchRecordingEdit("Save Milestone", std::move(form));
}

bool Editor::saveNamedMilestone(const juce::String& name, const juce::String& note)
{
    if (writingProject)
    {
        setStatus("Saving project...");
        return false;
    }
    ProjectMilestone milestone;
    milestone.name = name;
    milestone.note = note;
    milestone.parent = milestoneBase;
    if (const auto error = session.saveMilestone(projectFile, projectView(), milestone); error.isNotEmpty())
    {
        setStatus(error);
        return false;
    }
    milestoneBase = milestone.id;
    refreshProjectHistory();
    rememberProjectPanels();
    setStatus(tr("Milestone saved") + "  " + milestone.name);
    return true;
}

void Editor::restoreMilestone(const ProjectMilestone& milestone)
{
    if (writingProject) return setStatus("Saving project...");
    if (!projectFile.existsAsFile() || session.hasRecording() || confirming || chooser != nullptr) return;
    ProjectMilestone checkpoint;
    checkpoint.name = (tr("Before restoring") + " " + milestone.name).substring(0, 120);
    checkpoint.parent = milestoneBase;
    if (const auto error = session.saveMilestone(projectFile, projectView(), checkpoint); error.isNotEmpty())
        return setStatus(error);
    if (!openProject(projectFile, false, {}, false, milestone.id)) refreshProjectHistory();
}

void Editor::finishHistoryCopy(const juce::File& file, const juce::String& error)
{
    showProjectSaveActivity(false);
    updateControls();
    if (error.isNotEmpty()) setStatus(error);
    else showFileSaved(savedFileMessage(file.getParentDirectory().getFileName()), file, true);
    if (saveCompletedTake()) return;
    if (std::exchange(quitAfterProjectSave, false)) requestQuit();
}

void Editor::saveEditCopy(int row, uint64_t revision, uint64_t settings)
{
    if (writingProject || projectOpenJob || session.hasRecording()) return;
    auto state = session.snapshotAtEdit(row, revision, settings);
    if (!state) return setStatus("The edit history changed. Choose the step again.");
    auto snapshot = std::make_shared<ProjectSaveSnapshot>(std::move(*state));
    auto view = projectView();
    view.trackHeights.clear();
    for (const auto& track : snapshot->project.tracks)
    {
        const auto index = trackIndex(track.id);
        view.trackHeights.push_back(index >= 0 ? timeline.targetTrackHeight(index) : collapsedTrackHeight);
    }
    view.selectedTrack = view.selectedClip = -1;
    view.selectedClips.clear();
    view.selectedMidi.clear();
    view.selectedMidiClips.clear();
    view.pianoTrack.clear();
    view.pianoClip.clear();
    view.milestoneBase.clear();
    chooseProjectFolder("Save copy from here...", projectCopyName() + " - Edit " + juce::String(row + 1),
        [snapshot, view = std::move(view)](Editor& editor, const juce::File& file) {
            if (editor.writingProject || editor.projectOpenJob) return;
            editor.showProjectSaveActivity(true);
            const juce::Component::SafePointer<Editor> safe(&editor);
            try
            {
                auto copy = std::make_shared<ScheduledProjectSave>(std::move(*snapshot), ProjectSaveResult{file, view},
                    true, ProjectSaveMode::portable, juce::File{}, [safe](ProjectSaveResult result) {
                        if (safe) safe->finishHistoryCopy(result.file, result.error);
                    }, [safe] { return safe && !safe->editorClosing; });
                copy->step();
            }
            catch (const std::exception&) { editor.finishHistoryCopy(file, "Could not start the project save."); }
        });
}

void Editor::saveMilestoneCopy(const ProjectMilestone& milestone)
{
    if (writingProject || projectOpenJob || session.hasRecording() || !projectFile.existsAsFile()) return;
    chooseProjectFolder("Save copy from here...", projectCopyName() + " - " + milestone.name,
        [source = projectFile, id = milestone.id](Editor& editor, const juce::File& file) {
            if (editor.projectFile != source || editor.writingProject || editor.projectOpenJob) return;
            editor.showProjectSaveActivity(true);
            const juce::Component::SafePointer<Editor> safe(&editor);
            const auto started = juce::Thread::launch([safe, file, source, id] {
                juce::String error;
                try
                {
                    PreparedProject prepared;
                    error = Session::prepareMilestone(source, id, prepared);
                    if (error.isEmpty())
                    {
                        prepared.info.view.milestoneBase.clear();
                        ProjectSaveSnapshot snapshot{std::move(prepared.arrangement), std::move(prepared.memo),
                            prepared.rates, std::move(prepared.metadata), std::move(prepared.undo), std::move(prepared.redo)};
                        error = Session::savePreparedProject(snapshot, file, true, prepared.info.view, nullptr, ProjectSaveMode::portable, {});
                    }
                }
                catch (const std::exception&) { error = "Could not save the project file."; }
                juce::MessageManager::callAsync([safe, file, error] {
                    if (safe) safe->finishHistoryCopy(file, error);
                });
            });
            if (!started) editor.finishHistoryCopy(file, "Could not start the project save.");
        });
}
}
