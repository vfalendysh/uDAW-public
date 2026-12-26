#include "Editor.h"
#include "../EditLockChecks.h"
#include "../StemSeparationView.h"

namespace studio::app
{
// The editor owns the dialog across modal sessions. Only an explicit
// background request keeps its draft alive after a dismissal.
void Editor::presentStemWindow()
{
    auto* view = static_cast<stemSeparation::View*>(stemWindow->getContentComponent());
    if (view->progress.getParentComponent()) removeChildComponent(&view->progress);
    stemWindow->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe = juce::Component::SafePointer<Editor>(this),
         dialog = juce::Component::SafePointer<juce::DialogWindow>(stemWindow.get())](int) {
            if (!safe || !dialog || safe->stemWindow.get() != dialog.getComponent() || dialog->isCurrentlyModal()) return;
            auto* form = static_cast<stemSeparation::View*>(dialog->getContentComponent());
            if (!form->progress.getParentComponent()) safe->stemWindow.reset();
        }), false);
}

void Editor::showStemSeparation()
{
    namespace separation = stemSeparation;
    if (stemWindow || !enabledCommand(editSeparateStems)) return;
    const auto project = session.arrangement();
    const auto target = recordingToolTarget(project, false);
    if (!target) return;
    const auto original = project.clips[static_cast<size_t>(*target)];
    const auto track = project.tracks[static_cast<size_t>(original.track)];
    const auto canAddSix = project.tracks.size() + separation::tracksNeeded(separation::Model::six) <= 64;
    auto form = std::make_unique<separation::View>(original, !lockedClip(project, original, false), canAddSix);
    const juce::Component::SafePointer<Editor> safe(this);
    const juce::Component::SafePointer<separation::View> view(form.get());

    struct Draft
    {
        juce::File python;
        separation::Stems stems;
        std::array<std::shared_ptr<const AudioSource>, 2> previews;
        std::shared_ptr<std::atomic<bool>> work, previewWork;
        uint64_t revision = 0, previewRequest = 0;
        double rate = 0;
        bool resumePlayback = false;
    };
    auto draft = std::make_shared<Draft>();
    draft->python = stemSeparationPython;
    draft->revision = project.revision;
    draft->rate = session.sampleRate();
    form->setPython(draft->python);
    const auto canUseDraft = [draft](const Editor& editor) {
        return !editor.projectOpenJob && !editor.session.hasRecording() && !editor.takeFinishThread.joinable() &&
            editor.session.revision() == draft->revision && editor.session.sampleRate() == draft->rate;
    };
    const auto stopAudition = [safe, draft, canUseDraft] {
        if (draft->previewWork) draft->previewWork->store(true, std::memory_order_relaxed);
        draft->previewWork.reset();
        const auto request = std::exchange(draft->previewRequest, 0);
        const auto resume = std::exchange(draft->resumePlayback, false);
        if (auto* editor = safe.getComponent(); editor && !editor->editorClosing)
        {
            if (request != 0 && request == editor->soundPreviewRequest) editor->stopSoundPreview();
            if (resume && canUseDraft(*editor) && !editor->session.isPlaying()) editor->session.togglePlayback();
            editor->updateControls();
        }
    };
    form->stop = [draft] { if (draft->work) draft->work->store(true, std::memory_order_relaxed); };
    form->closing = stopAudition;
    form->runInBackground = [safe, view] {
        if (!safe || !view || !safe->stemWindow || !safe->stemSeparationCancel) return;
        safe->addAndMakeVisible(view->progress);
        safe->layoutToast();
        view->progress.toFront(false);
        safe->stemWindow->exitModalState(0);
        safe->stemWindow->setVisible(false);
        safe->timeline.grabKeyboardFocus();
    };
    form->progress.onClick = [safe, view] {
        if (safe && view && safe->stemWindow && view->progress.getParentComponent()) safe->presentStemWindow();
    };
    form->modelChanged = [draft, view, stopAudition] {
        stopAudition();
        draft->stems.clear();
        draft->previews = {};
        if (view) view->setAudition(0);
    };

    form->launch = [safe, view, draft, original, canUseDraft, stopAudition](separation::View::Job job, separation::Model model) {
        auto* editor = safe.getComponent();
        if (!editor || !view) return false;
        if (!canUseDraft(*editor))
        {
            view->invalidate("The project changed. Reopen stem separation for the current clip.");
            return false;
        }
        if (editor->stretchBusy || draft->work)
        {
            view->setStatus("Finish the current audio edit first.");
            return false;
        }
        stopAudition();
        view->setAudition(0);
        const auto work = std::make_shared<std::atomic<bool>>(false);
        draft->work = work;
        const auto budget = editor->session.audioMemoryAvailable();
        const bool installing = job == separation::View::Job::install;
        const auto progress = installing ? std::make_shared<juce::TemporaryFile>(".stage") : nullptr;
        if (!installing) editor->stretchBusy = true;
        editor->stemSeparationCancel = work;
        view->start(job);
        if (progress) view->monitorInstall(progress->getFile());
        const auto python = draft->python;
        separation::Run run;
       #if defined(UDAW_ENABLE_TESTS)
        run = editor->stemSeparationTestRun;
       #endif
        if (juce::Thread::launch([safe, view, draft, original, job, model, work, python, budget, progress, run = std::move(run), canUseDraft] {
            separation::Stems stems;
            separation::Report report;
            auto resolved = python;
            try
            {
                if (job == separation::View::Job::check && !resolved.existsAsFile())
                {
                    resolved = separation::managedPython();
                    if (!resolved.existsAsFile()) resolved = separation::findPython();
                }
                if (job == separation::View::Job::install)
                {
                    auto managed = separation::managedPython();
                   #if defined(UDAW_ENABLE_TESTS)
                    // Keep simulated installs outside the user's managed Python environment.
                    juce::TemporaryFile fixture;
                    if (run) managed = fixture.getFile().getChildFile("Scripts/python.exe");
                    const juce::ScopeGuard cleanup{[&] {
                        if (run)
                        {
                            managed.deleteFile();
                            managed.getParentDirectory().deleteFile();
                            fixture.getFile().deleteFile();
                        }
                    }};
                   #endif
                    const auto base = resolved == managed ? separation::findPython() : resolved;
                    report = separation::installPackages(base, managed.getParentDirectory().getParentDirectory(),
                                                         model, *work, run, progress->getFile());
                    if (report.outcome == separation::Outcome::ready || report.outcome == separation::Outcome::missingModel)
                        resolved = managed;
                }
                else if (job == separation::View::Job::separate)
                    report = separation::separate(original, resolved, model, budget, *work, stems, run);
                else
                    report = separation::preflight(resolved, model, job == separation::View::Job::download, *work, run);
            }
            catch (const std::exception&)
            {
                report = {job == separation::View::Job::install ? separation::Outcome::installFailed :
                          job == separation::View::Job::download ? separation::Outcome::downloadFailed : separation::Outcome::processing,
                          "Could not complete stem separation setup or processing."};
            }
            juce::MessageManager::callAsync([safe, view, draft, work, progress, canUseDraft, report = std::move(report),
                                             stems = std::move(stems), resolved]() mutable {
                auto* editor = safe.getComponent();
                if (!editor || editor->stemSeparationCancel != work) return;
                if (!progress) editor->stretchBusy = false;
                editor->stemSeparationCancel.reset();
                draft->work.reset();
                editor->updateControls();
                if (work->load(std::memory_order_relaxed)) report = {separation::Outcome::cancelled};
                if (progress)
                {
                    const bool installed = report.outcome == separation::Outcome::ready ||
                                           report.outcome == separation::Outcome::missingModel;
                    if (installed) editor->stemSeparationPython = resolved;
                    if (view && view->progress.getParentComponent())
                    {
                        editor->stemWindow.reset();
                        editor->setStatus(report.outcome == separation::Outcome::cancelled ? "Package setup stopped." :
                            report.outcome == separation::Outcome::missingModel ? "Packages installed. Download the stem model next." :
                            installed ? "Stem separation packages installed." : "Stem package installation failed. Check setup.");
                        return;
                    }
                }
                if (!view || !view->isShowing()) return;
                if (!canUseDraft(*editor))
                    view->invalidate("The project changed before stem separation completed.");
                else if (report.outcome == separation::Outcome::ready && !stems.empty())
                {
                    draft->stems = std::move(stems);
                    draft->previews = {};
                    view->finish(std::move(report), true);
                }
                else
                {
                    if (report.outcome != separation::Outcome::cancelled && resolved != draft->python)
                    {
                        editor->stemSeparationPython = draft->python = resolved;
                        view->setPython(resolved);
                    }
                    view->finish(std::move(report));
                }
            });
        })) return true;
        editor->stretchBusy = false;
        editor->stemSeparationCancel.reset();
        draft->work.reset();
        view->finish({separation::Outcome::processing, "Could not start the stem separation worker."});
        return false;
    };

    form->choosePython = [safe, view, draft] {
        if (!safe || !view) return;
        safe->choosePath("Choose Python with Demucs and soundfile installed", draft->python,
       #if JUCE_WINDOWS
            "*.exe",
       #else
            "*",
       #endif
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [view, draft](Editor& editor, const juce::File& file) {
                if (!view || !view->isShowing()) return;
                editor.stemSeparationPython = draft->python = file;
                draft->stems.clear();
                draft->previews = {};
                view->setPython(file);
                view->launch(separation::View::Job::check, view->selectedModel());
            });
    };

    form->listen = [safe, view, draft, original, track, canUseDraft, stopAudition](int side) {
        auto* editor = safe.getComponent();
        if (!editor || !view) return;
        if (side == 0)
        {
            stopAudition();
            view->setAudition(0);
            return;
        }
        if (!canUseDraft(*editor))
        {
            stopAudition();
            view->invalidate("The project changed before the stems could be auditioned.");
            return;
        }
        if (draft->previewWork) draft->previewWork->store(true, std::memory_order_relaxed);
        const auto play = [safe, view, draft, canUseDraft, side](std::shared_ptr<const AudioSource> audio) {
            auto* current = safe.getComponent();
            if (!view || !view->isShowing() || !current || !canUseDraft(*current)) return;
            if (!audio)
            {
                view->setStatus("Could not prepare this stem audition.");
                return;
            }
            auto offset = 0.0;
            if (draft->previewRequest != 0 && current->soundPreviewRequest == draft->previewRequest)
                offset = current->session.audioPreviewPosition().value_or(0);
            if (current->session.isPlaying())
            {
                current->session.togglePlayback();
                draft->resumePlayback = true;
            }
            draft->previewRequest = ++current->soundPreviewRequest;
            const auto started = current->session.previewAudio(audio, false, true, offset);
            view->setAudition(started ? side : 0);
            view->setStatus(started ? (side == 1 ? "Auditioning the original." : "Auditioning the stem group.") :
                "Could not play the stem audition.");
            current->updateControls();
        };
        const auto index = static_cast<size_t>(side - 1);
        if (draft->previews[index]) return play(draft->previews[index]);
        const auto work = std::make_shared<std::atomic<bool>>(false);
        draft->previewWork = work;
        const auto stems = draft->stems;
        const auto budget = editor->session.audioMemoryAvailable();
        view->setStatus("Preparing stem audition...");
        if (!juce::Thread::launch([draft, original, track, stems, work, budget, play, index] {
            std::shared_ptr<const AudioSource> audio;
            try
            {
                audio = separation::audition(original, track, index == 0
                    ? std::span<const std::shared_ptr<const AudioSource>>{} : std::span{stems}, draft->rate, budget, *work);
            }
            catch (const std::exception&) {}
            juce::MessageManager::callAsync([draft, work, play, index, audio = std::move(audio)] {
                if (draft->previewWork != work || work->load(std::memory_order_relaxed)) return;
                draft->previewWork.reset();
                draft->previews[index] = audio;
                play(audio);
            });
        }))
        {
            draft->previewWork.reset();
            view->setStatus("Could not start the stem audition.");
        }
    };
    form->commit = [safe, view, draft, target = *target, original, canUseDraft](bool useStems) -> juce::String {
        auto* editor = safe.getComponent();
        if (!editor || !view || !canUseDraft(*editor))
            return "The project changed before the stems could be added.";
        std::vector<juce::Uuid> added;
        if (const auto error = editor->session.commitSeparatedStems(target, original, draft->revision, draft->stems, useStems, added);
            error.isNotEmpty()) return error;
        draft->revision = editor->session.revision();
        editor->midiEdited();
        editor->scrollTrackIntoView(editor->trackIndex(added.front()));
        editor->setStatus(useStems ? "Added the stem group and muted the source clip." :
            "Added a muted stem group and kept the source clip.");
        return {};
    };
    stemWindow.reset(createSettingsDialog(std::move(form), *this, tr("Separate stems")));
    stemWindow->setComponentID("stem-separation-window");
    presentStemWindow();
    if (view) view->launch(separation::View::Job::check, view->selectedModel());
}
}
