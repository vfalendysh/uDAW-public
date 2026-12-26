#include "Editor.h"
#include "../SamplerPadView.h"

namespace studio::app
{
void Editor::showSamplerPads(const juce::File& initialFile)
{
    const auto track = selectedTrackData();
    if (!track || !track->isMidi || track->isGroup || track->frozen || track->editLock != EditLock::none ||
        projectOpenJob || session.hasRecording()) return;

    auto form = std::make_unique<SamplerPadView>(track->sampleInstrument);
    auto* view = form.get();
    const juce::Component::SafePointer<SamplerPadView> safeView(view);
    const juce::Component::SafePointer<Editor> safe(this);
    const auto revision = session.revision();
    form->commit = [safe, id = track->id, revision](SampleInstrument bank) {
        auto* editor = safe.getComponent();
        if (!editor || editor->projectOpenJob || !editor->session.setSampleInstrument(id, std::move(bank), revision))
            return false;
        editor->stopSoundPreview();
        editor->midiEdited();
        return true;
    };
    form->audition = [safe, patch = *track](SampleInstrument bank, int note) {
        if (auto* editor = safe.getComponent()) editor->previewSamplerNote(patch, std::move(bank), note);
    };
    form->readDrag = [safe](const juce::DragAndDropTarget::SourceDetails& details) -> std::optional<SampleInstrument> {
        auto* editor = safe.getComponent();
        if (!editor || editor->projectOpenJob || details.sourceComponent.get() != &editor->timeline ||
            editor->session.hasRecording()) return {};
        auto sample = editor->timeline.samplerDragSample;
        return sample.valid() ? std::optional{std::move(sample)} : std::nullopt;
    };
    form->loadFile = [safe, safeView](size_t slot, bool relink, juce::File file) {
        auto* editor = safe.getComponent();
        auto* padView = safeView.getComponent();
        if (!editor || !padView) return;
        const auto request = ++padView->loadRequest;
        const auto finish = [safeView, request, slot, relink](Editor& destination, SampleInstrument sample, const juce::String& error) {
            if (auto* current = safeView.getComponent(); current && current->isShowing() &&
                current->loadRequest == request && !destination.projectOpenJob)
                current->loaded(slot, relink, std::move(sample), error);
        };
        editor->decodeSamplerFile(std::move(file), [finish](Editor& destination, SampleInstrument sample) {
            finish(destination, std::move(sample), {});
        }, [finish](Editor& destination, juce::String error) { finish(destination, {}, error); });
    };
    form->loadSelectedClip = [safe, safeView](size_t slot) {
        auto* editor = safe.getComponent();
        auto* padView = safeView.getComponent();
        if (!editor || !padView) return;
        const auto project = editor->session.arrangement();
        const auto selection = editor->timeline.selection();
        if (editor->projectOpenJob || editor->session.hasRecording() || editor->timeline.hasMixedSelection() ||
            selection.size() != 1 || !juce::isPositiveAndBelow(selection.front(), project.clips.size()))
        {
            padView->loaded(slot, false, {}, "Select one audio clip on the timeline.");
            return;
        }
        const auto request = ++padView->loadRequest;
        editor->previewWorker.addJob([safe, safeView, slot, request, revision = project.revision,
            clip = project.clips[static_cast<size_t>(selection.front())], rate = editor->session.sampleRate(),
            budget = editor->session.audioMemoryAvailable(), bpm = project.bpm, meter = project.signature, map = project.tempoChanges] {
            SampleInstrument sample;
            const auto error = Session::renderSamplerClip(clip, rate, budget, {bpm, meter, map}, sample);
            juce::MessageManager::callAsync([safe, safeView, slot, request, revision, sample = std::move(sample), error]() mutable {
                auto* destination = safe.getComponent();
                auto* current = safeView.getComponent();
                if (!destination || destination->projectOpenJob || !current || !current->isShowing() ||
                    current->loadRequest != request) return;
                current->loaded(slot, false, std::move(sample), revision == destination->session.revision() ?
                                error : "The timeline changed before the sample was ready.");
            });
        });
    };
    launchLiveSoundTool("Drum Pads", std::move(form), samplerWindow);
    view->loadInitialFile(initialFile);
}
}
