#include "Editor.h"
#include "EditorProjectJobs.h"
#include "../Project/PluginCapture.h"
#include "../ProjectFiles.h"

namespace studio::app
{
namespace
{
constexpr juce::uint32 recoveryIntervalMs = 15000;
}

void Editor::openRecovery(const RecoverySnapshot& snapshot, const juce::File& relinkFolder)
{
    openProject(snapshot.file, false, snapshot, false, juce::Uuid::null(), relinkFolder);
}

juce::String Editor::recoveryLockName(const juce::File& folder)
{
    return "MyDawRecovery-" + juce::String(folder.getFullPathName().toLowerCase().hashCode64());
}

juce::File Editor::recoveryFile() const { return recoveryFolder.getChildFile(projectFiles::autosave); }

std::optional<Editor::RecoverySnapshot> Editor::availableRecovery() const
{
    std::vector<juce::File> files;
    const auto addSnapshots = [&](const juce::File& folder) {
        files.push_back(folder.getChildFile(projectFiles::autosave));
        files.push_back(folder.getChildFile(projectFiles::legacyAutosave));
    };
    addSnapshots(recoveryRoot);
    for (const auto& folder : recoveryRoot.findChildFiles(juce::File::findDirectories, false))
    {
        const auto name = folder.getFileName();
        const juce::Uuid id(name);
        if (folder != recoveryFolder && !id.isNull() && id.toString() == name)
            addSnapshots(folder);
    }
    const auto latest = [](const juce::File& file) {
        return std::max(file.getLastModificationTime(), Session::previousProjectFile(file).getLastModificationTime());
    };
    const auto hasSnapshot = [](const juce::File& file) {
        return file.existsAsFile() || Session::previousProjectFile(file).existsAsFile();
    };
    std::sort(files.begin(), files.end(), [&](const juce::File& a, const juce::File& b) { return latest(a) > latest(b); });
    for (const auto& file : files)
        if (hasSnapshot(file) && (!claimedRecovery || file != claimedRecovery->file))
        {
            auto lock = std::make_shared<juce::InterProcessLock>(recoveryLockName(file.getParentDirectory()));
            if (lock->enter(0) && hasSnapshot(file))
                return RecoverySnapshot{file, std::move(lock)};
        }
    return {};
}

void Editor::deleteRecovery(const juce::File& file)
{
    const auto folder = file.getParentDirectory();
    if (folder == recoveryRoot)
    {
        if (!file.existsAsFile() || file.deleteFile())
        {
            Session::previousProjectFile(file).deleteFile();
            const auto native = folder.getChildFile(projectFiles::autosave);
            const auto legacy = folder.getChildFile(projectFiles::legacyAutosave);
            if (!native.existsAsFile() && !legacy.existsAsFile() &&
                !Session::previousProjectFile(native).existsAsFile() && !Session::previousProjectFile(legacy).existsAsFile())
                folder.getChildFile("Audio").deleteRecursively();
        }
    }
    else if (folder.getParentDirectory() == recoveryRoot)
        folder.deleteRecursively();
}

void Editor::clearRecovery(const juce::File& keep)
{
    const auto remove = [&](const juce::File& file) {
        if (file == keep) return;
        if (recoveryJob && recoveryJob->file == file) recoveryJob->discard = true;
        else deleteRecovery(file);
    };
    recoverySaveRequested = false;
    // A first save may still be capturing plug-ins, before any folder exists.
    if (ownsRecoveryFolder) remove(recoveryFile());
    if (claimedRecovery)
    {
        remove(claimedRecovery->file);
        claimedRecovery.reset();
    }
    recoveryFallback = juce::File{};
    recoveredKey = {};
}

void Editor::advanceRecoverySave()
{
    if (!recoveryJob || !recoveryJob->prepared) return;
    auto& job = *recoveryJob;
    if (job.discard || editorClosing)
    {
        job.prepared.reset();
        job.ready.store(true, std::memory_order_release);
        return;
    }
    if (!job.immediate && (session.isPlaying() || session.hasRecording()))
    {
        // Transport restarted between plug-ins. Keep the last durable recovery
        // and take a fresh snapshot as soon as the session is idle again.
        job.superseded = true;
        lastRecoveryCheck = juce::Time::getMillisecondCounter() - recoveryIntervalMs;
    }
    if (job.superseded)
    {
        job.prepared.reset();
        job.ready.store(true, std::memory_order_release);
        return;
    }
    if (writingProject) return;
    try
    {
        if (job.prepared->captureNextPlugin()) return;
        auto snapshot = std::move(job.prepared->snapshot);
        job.prepared.reset();
        job.key = {snapshot.project.revision, snapshot.settingsRevision, snapshot.plugInChanges, job.key[3]};
        recoveryThread = std::thread([work = &job, snapshot = std::move(snapshot)] {
            try
            {
                work->error = Session::savePreparedProject(snapshot, work->file, true, work->view, nullptr,
                    ProjectSaveMode::recovery, {}, nullptr, work->target);
            }
            catch (const std::exception&)
            {
                work->error = "Could not save the project file.";
            }
            work->ready.store(true, std::memory_order_release);
        });
    }
    catch (const udaw::project::PluginCaptureError& error)
    {
        job.prepared.reset();
        job.error = error.message;
        job.ready.store(true, std::memory_order_release);
    }
    catch (const std::exception&)
    {
        job.prepared.reset();
        job.error = "Could not start a recovery snapshot.";
        job.ready.store(true, std::memory_order_release);
    }
}

void Editor::finishRecoverySave()
{
    advanceRecoverySave();
    if (!recoveryJob || !recoveryJob->ready.load(std::memory_order_acquire)) return;
    if (recoveryThread.joinable()) recoveryThread.join();
    auto job = std::move(recoveryJob);
    if (job->discard)
        deleteRecovery(job->file);
    else if (job->error.isEmpty() && !job->superseded)
    {
        if (recoveryFallback == job->file) recoveryFallback = juce::File{};
        reportedRecoveryFailure = false;
        recoveredKey = job->key;
    }
    else if (!job->error.isEmpty() && !editorClosing && !std::exchange(reportedRecoveryFailure, true))
        showProjectFailure("Save Project", trf("Could not write a recovery snapshot. {0}", {tr(job->error)}), true);
}

void Editor::updateRecovery(bool immediate)
{
    recoverySaveRequested |= immediate;
    const auto now = juce::Time::getMillisecondCounter();
    if (recoveryJob || confirming || chooser || writingProject || projectOpenJob)
        return;
    if (!recoverySaveRequested && (now - lastRecoveryCheck < recoveryIntervalMs || session.hasRecording() || session.isPlaying() ||
        (settingsWindow && settingsWindow->isVisible()) || (patchWindow && patchWindow->isVisible())))
        return;
    const auto urgent = std::exchange(recoverySaveRequested, false);
    lastRecoveryCheck = now;
    const auto autosave = claimedRecovery ? claimedRecovery->file : recoveryFile();
    const auto key = std::array{session.revision(), session.projectSettingsRevision(), session.pluginChanges(), editingViewRevision};
    if ((key[0] == savedRevision && key[1] == savedSettingsRevision && key[2] == savedPluginChanges && key[3] == savedEditingViewRevision) ||
        (key == recoveredKey && autosave.existsAsFile()))
        return;
    if (!claimedRecovery && !ownsRecoveryFolder)
    {
        if (!std::exchange(reportedRecoveryFailure, true))
            showProjectFailure("Save Project", "Could not lock the recovery folder.", true);
        return;
    }
    try
    {
        auto job = std::make_unique<RecoverySaveJob>();
        job->immediate = urgent;
        job->file = autosave;
        if (claimedRecovery) job->claim = claimedRecovery->lock;
        job->prepared = std::make_unique<ProjectSavePreparation>(session.snapshotForSave(ProjectSaveMode::recovery));
        job->prepared->snapshot.keepRecoveryFallback = recoveryFallback == autosave;
        job->key[3] = key[3];
        job->view = projectView();
        job->target = projectFile;
        recoveryJob = std::move(job);
    }
    catch (const std::exception&)
    {
        if (!std::exchange(reportedRecoveryFailure, true))
            showProjectFailure("Save Project", "Could not start a recovery snapshot.", true);
    }
}

void Editor::offerRecovery(bool startup, std::function<void()> finished)
{
    if (confirming)
        return;
    const auto snapshot = availableRecovery();
    if (!snapshot)
    {
        if (finished) finished();
        return;
    }
    confirming = true;
    juce::AlertWindow::showYesNoCancelBox(juce::MessageBoxIconType::QuestionIcon,
        "Recover autosave", "uDAW found a recovery snapshot. Open it to restore the unsaved project?",
        "Recover", "Discard Snapshot", "Keep for Later", this,
        juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<Editor>(this), startup, snapshot = *snapshot, finished = std::move(finished)](int result) mutable {
            if (auto* editor = safe.getComponent())
            {
                editor->confirming = false;
                if (result == 1)
                {
                    const auto action = [snapshot](Editor& target) { target.openRecovery(snapshot); };
                    if (startup) action(*editor);
                    else editor->confirmBeforeReplacing(action);
                }
                else if (result == 2)
                {
                    editor->deleteRecovery(snapshot.file);
                    if (!snapshot.file.existsAsFile() && !Session::previousProjectFile(snapshot.file).existsAsFile())
                    {
                        editor->offerRecovery(startup, std::move(finished));
                        return;
                    }
                }
                if (finished) finished();
            }
        }));
}
}
