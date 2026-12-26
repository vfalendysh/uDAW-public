#include "Editor.h"
#include "../ClipPitchEnvelopeView.h"

namespace studio::app
{
void Editor::showClipPitchEnvelope(Clip opening, int index, uint64_t revision)
{
    if (pitchEnvelopeWindow && pitchEnvelopeWindow->isShowing()) { pitchEnvelopeWindow->toFront(true); return; }
    if (!waveformEditorWindow || session.hasRecording() || stretchBusy || session.revision() != revision ||
        opening.loop || opening.compound || opening.offlineFx || !opening.validSourceBounds() || opening.source->disk)
        return;
    auto form = std::make_unique<ClipPitchEnvelopeView>(opening);
    const juce::Component::SafePointer<ClipPitchEnvelopeView> view(form.get());
    const juce::Component::SafePointer<Editor> safe(this);
    const auto owner = std::make_shared<uint64_t>(0);
    form->stopPreview = [safe, owner] {
        if (safe && *owner && safe->soundPreviewRequest == *owner) safe->stopSoundPreview();
        *owner = 0;
    };
    form->audition = [safe, view, owner, opening, revision](ClipPitchEnvelope points, double from) {
        if (!safe || !view || safe->session.revision() != revision || safe->session.hasRecording()) return;
        if (safe->session.isPlaying())
        {
            const auto position = safe->session.position();
            safe->session.stop();
            safe->session.seek(position);
        }
        safe->stopSoundPreview();
        safe->auditionClipEdit(juce::Component::SafePointer<SoundToolView>(view.getComponent()), owner, opening, revision,
            [points = std::move(points), from](Clip& item, int64_t budget) mutable {
                if (const auto error = updateClipPitchEnvelope(item, std::move(points), budget); error.isNotEmpty()) return error;
                if (from > 0) item = item.section(item.start + from, item.end());
                return juce::String{};
            });
    };
    form->submit = [safe, view, opening, index, revision](ClipPitchEnvelope points) {
        if (!safe || !view || safe->session.revision() != revision || safe->session.hasRecording()) return false;
        const auto budget = safe->session.audioMemoryAvailable();
        return juce::Thread::launch([safe, view, opening, index, revision, budget, points = std::move(points)]() mutable {
            auto result = opening;
            juce::String error;
            try { error = updateClipPitchEnvelope(result, std::move(points), budget); }
            catch (const std::bad_alloc&) { error = "Could not allocate audio for the transposition envelope."; }
            juce::MessageManager::callAsync([safe, view, opening, index, revision, result = std::move(result), error]() mutable {
                if (!safe || !view || !view->isShowing()) return;
                if (error.isNotEmpty()) { view->finish(error); return; }
                if (opening == result) { view->finish({}); return; }
                if (!safe->session.installRenderedClips({{index, std::move(result)}}, revision))
                {
                    view->finish("The clip changed before the transposition envelope could be applied.");
                    return;
                }
                safe->midiEdited();
                safe->setStatus("Transposition envelope applied.");
                view->finish({});
                if (safe->waveformEditorWindow) safe->waveformEditorWindow->closeButtonPressed();
            });
        });
    };
    auto* window = launchSettingsDialog(std::move(form), *waveformEditorWindow, tr("Transposition envelope"));
    window->setComponentID("clip-pitch-envelope-window");
    pitchEnvelopeWindow = window;
}
}
