#include "Editor.h"
#include "../ReverseReverbView.h"

namespace studio::app
{
void Editor::showReverseReverb()
{
    if (!enabledCommand(editReverseReverb)) return;
    const auto project = session.arrangement();
    const auto selection = audioSelection(project);
    if (selection.size() != 1) return;
    const auto& [index, original] = selection.front();
    const auto rate = session.sampleRate();
    auto form = std::make_unique<ReverseReverbView>(original.visibleSyncOffset().has_value());
    const auto view = juce::Component::SafePointer<ReverseReverbView>(form.get());
    const auto safe = juce::Component::SafePointer<Editor>(this);
    struct Timing
    {
        double bpm;
        TimeSignature signature;
        std::vector<TempoChange> changes;
        TempoMap map() const { return {bpm, signature, changes}; }
    };
    auto timing = std::make_shared<const Timing>(Timing{project.bpm, project.signature, project.tempoChanges});
    auto previewRequest = std::make_shared<uint64_t>(0);
    form->locate = [original, rate, timing](ReverseReverb::Settings settings) {
        return ReverseReverb::placement(original, timing->map(), rate, settings);
    };
    form->stopPreview = [safe, previewRequest] {
        const auto request = std::exchange(*previewRequest, 0);
        if (auto* editor = safe.getComponent(); editor && request != 0 && editor->soundPreviewRequest == request)
            editor->stopSoundPreview();
    };
    form->isPreviewing = [safe, previewRequest] {
        auto* editor = safe.getComponent();
        return editor && *previewRequest != 0 && *previewRequest == editor->soundPreviewRequest && editor->session.isPreviewingAudio();
    };
    form->render = [safe, view, previewRequest, original, index, rate, timing, revision = project.revision]
        (ReverseReverb::Settings settings, bool save, std::shared_ptr<std::atomic<bool>> cancelled) {
        auto* editor = safe.getComponent();
        if (!editor || !view) return false;
        if (editor->session.hasRecording() || editor->takeFinishThread.joinable() || editor->stretchBusy ||
            editor->session.revision() != revision || editor->session.sampleRate() != rate || editor->projectOpenJob)
        {
            view->setStatus("The project changed or is busy. Reopen Reverse Reverb to try again.");
            return false;
        }
        if (!save) editor->stopSoundPreview();
        const auto request = save ? 0 : editor->soundPreviewRequest;
        *previewRequest = request;
        editor->stretchBusy = true;
        const auto started = juce::Thread::launch([safe, view, original, index, rate, timing, revision, request, save, settings, cancelled,
                                                   budget = editor->session.audioMemoryAvailable()]() mutable {
            Clip rendered;
            auto error = ReverseReverb::render(original, timing->map(), rate, budget, settings, *cancelled, rendered);
            const auto placement = ReverseReverb::placement(original, timing->map(), rate, settings);
            juce::MessageManager::callAsync([safe, view, index, rate, revision, request, save, placement, cancelled,
                                             rendered = std::move(rendered), error = std::move(error)]() mutable {
                auto* current = safe.getComponent();
                if (!current) return;
                current->stretchBusy = false;
                const auto* window = view ? view->findParentComponentOfClass<juce::DialogWindow>() : nullptr;
                if (!window || !window->isCurrentlyModal() || !view->isShowing()) return;
                if (cancelled->load(std::memory_order_relaxed) || (request != 0 && request != current->soundPreviewRequest))
                {
                    view->complete({}, false);
                    return;
                }
                if (error.isNotEmpty())
                {
                    view->complete(error, false);
                    return;
                }
                if (!rendered.source || !placement || current->session.revision() != revision ||
                    current->session.sampleRate() != rate || current->session.hasRecording() ||
                    current->takeFinishThread.joinable() || current->projectOpenJob)
                {
                    view->complete("The project changed before the reverse reverb could be applied.", false);
                    return;
                }
                if (save)
                {
                    int inserted = -1;
                    const auto track = rendered.track;
                    if (!current->session.addReverseReverb(index, std::move(rendered), revision, inserted))
                    {
                        view->complete("Could not add the reverse reverb to this track.", false);
                        return;
                    }
                    current->timeline.select(inserted, track);
                    current->midiEdited();
                    current->setStatus("Added the reverse reverb swell.");
                    view->complete({}, true);
                }
                else
                {
                    const auto playing = current->session.previewAudio(rendered.source);
                    const auto marker = static_cast<double>(placement->anchor - placement->start) /
                                        (placement->end - placement->start);
                    view->complete(playing ? "Playing reverse reverb preview." : "Could not play the preview.",
                                   false, std::move(rendered.source), marker);
                }
            });
        });
        if (!started)
        {
            editor->stretchBusy = false;
            view->setStatus("Could not start the reverse reverb render.");
        }
        return started;
    };
    form->settingsChanged();
    auto* window = launchSettingsDialog(std::move(form), *this, tr("Reverse reverb"));
    window->setComponentID("reverse-reverb-window");
}
}
