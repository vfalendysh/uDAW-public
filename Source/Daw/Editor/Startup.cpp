#include "Editor.h"
#include "EditorProjectJobs.h"
#include "../Application/StartupProject.h"
#include "../ProjectExchange.h"

namespace studio::app
{
void Editor::requestQuit(std::optional<LooperSaveState> discardLooperRevision)
{
    if (recordingRecoveryDialogs != 0)
    {
        quitAfterRecordingRecovery = true;
        return;
    }
    if (projectOpenJob)
    {
        quitAfterProjectOpen = true;
        if (projectOpenJob->exchange) projectOpenJob->cancelled.store(true, std::memory_order_relaxed);
        return;
    }
    if (writingProject)
    {
        quitAfterProjectSave = true;
        return;
    }
    if (session.hasRecording() || takeFinishThread.joinable())
    {
        quitAfterTake = true;
        stopTake();
        return;
    }
    if (confirming || chooser != nullptr) return;
    if (looperSession.hasRecording() || looperFinishThread.joinable())
    {
        quitAfterLooperTake = true;
        looperSession.requestRecordingStop();
        return;
    }
    const auto looperRevision = looperSaveState();
    if (discardLooperRevision != looperRevision && hasUnsavedAutoLooperTakes())
    {
        confirming = true;
        const auto safe = juce::Component::SafePointer<Editor>(this);
        juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, tr("Unsaved Auto Looper takes"),
            tr("The Auto Looper has unsaved takes. Cancel to save them, or quit and discard them."),
            tr("Discard and Quit"), tr("Cancel"), this, juce::ModalCallbackFunction::create([safe, looperRevision](int result) {
                if (!safe) return;
                safe->confirming = false;
                if (result != 0) safe->requestQuit(looperRevision);
            }));
        return;
    }
    confirmBeforeReplacing([looperRevision](Editor& editor) {
        if (editor.session.hasRecording() || editor.looperSession.hasRecording() ||
            (editor.looperSaveState() != looperRevision && editor.hasUnsavedAutoLooperTakes()))
            editor.requestQuit();
        else
        {
            editor.clearRecovery();
            juce::JUCEApplicationBase::quit();
        }
    });
}

std::vector<juce::File> Editor::recentProjects() const { return preferences.read().recentProjects; }

const juce::File& Editor::currentProject() const { return projectFile; }

bool Editor::reportsUnavailableInput() const { return toast.lastMessage().contains("(unavailable)"); }

void Editor::showFirstRunSetup(std::function<void()> finished) { showInitialSetup(std::move(finished)); }

void Editor::restoreLastProject(bool skipPlugins, ProjectLoadingView* splash, std::function<void()> ready)
{
    safeStartup = skipPlugins;
    interactiveProjectLoading = splash != nullptr;
    if (splash && !skipPlugins)
    {
        const auto file = startupProject(juce::JUCEApplicationBase::getCommandLineParameterArray());
        if (file != juce::File{})
        {
            // Give an explicit Open With request priority over reopening the last project.
            // Let the usual loader handle missing files, recovery and plug-in warnings.
            beginProjectOpen(file, false, false, splash, std::move(ready));
            return;
        }
    }
    const auto state = preferences.read();
    if (state.settings.autoOpenLastProject && !state.recentProjects.empty())
    {
        if (splash)
        {
            beginProjectOpen(state.recentProjects.front(), true, skipPlugins, splash, std::move(ready));
            return;
        }
        openProject(state.recentProjects.front(), true);
    }
    if (ready) ready();
}

void Editor::offerStartupRecovery(bool openHub)
{
    if (!openHub)
    {
        offerRecovery(true);
        return;
    }
    const auto safe = juce::Component::SafePointer<Editor>(this);
    offerRecovery(true, [safe] {
        juce::MessageManager::callAsync([safe] { if (safe) safe->showStartHub(); });
    });
}

void Editor::requestOpenProject(const juce::File& file, bool skipPlugins)
{
    if (!enabledCommand(fileOpen)) return;
    const auto begin = [file, skipPlugins](Editor& target) {
        if (target.interactiveProjectLoading)
            target.beginProjectOpen(file, false, skipPlugins);
        else
            target.openProject(file, false, {}, false, juce::Uuid::null(), {}, skipPlugins);
    };
    if (projectExchange::fromFile(file))
    {
        if (writingProject) setStatus("Saving project...");
        else if (!isCurrentlyBlockedByAnotherModalComponent()) begin(*this);
        return;
    }
    confirmBeforeReplacing(begin);
}
}
