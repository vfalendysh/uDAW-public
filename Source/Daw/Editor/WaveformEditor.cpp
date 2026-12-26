#include "Editor.h"
#include "../EditLockChecks.h"
#include "../OfflineFxChain.h"
#include "../SelectionEffects.h"
#include "../SelectionEffectsView.h"
#include "../WaveformEditorView.h"

namespace studio::app
{
void Editor::showWaveformEditor(int index)
{
    if (waveformEditorWindow && waveformEditorWindow->isShowing())
    {
        waveformEditorWindow->toFront(true);
        return;
    }
    if (session.hasRecording() || stretchBusy) return;
    const auto project = session.arrangement();
    if (!juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size()))) return;
    const auto& opening = project.clips[static_cast<size_t>(index)];
    if (!opening.validSourceBounds() || studio::lockedClip(project, opening, false) ||
        project.tracks[static_cast<size_t>(opening.track)].frozen) return;
    if (opening.source->disk)
    {
        setStatus("Bounce a shorter range to open it in the waveform editor.");
        return;
    }
    const auto range = timeline.hasEditRange() ? timeline.editRange : bar.range;
    if (!opening.loop)
    {
        presentWaveformEditor(opening, index, project.revision, range, 0);
        return;
    }
    const auto budget = session.audioMemoryAvailable();
    const auto safe = juce::Component::SafePointer<Editor>(this);
    stretchBusy = true;
    setStatus("Preparing the loop waveform...");
    if (!juce::Thread::launch([safe, prepared = opening, index, range, revision = project.revision,
                              budget, bpm = project.bpm, meter = project.signature, tempo = project.tempoChanges]() mutable {
        const auto error = prepareWaveClip(prepared, budget, {bpm, meter, tempo});
        juce::MessageManager::callAsync([safe, prepared = std::move(prepared), index, range, revision, error] {
            if (!safe) return;
            safe->stretchBusy = false;
            if (error.isNotEmpty()) { safe->setStatus(error); return; }
            if (safe->session.revision() != revision || safe->session.hasRecording())
            {
                safe->setStatus("The clip changed while its waveform was being prepared.");
                return;
            }
            safe->presentWaveformEditor(prepared, index, revision, range,
                waveBytes(prepared.source->samples.getNumSamples(), prepared.source->samples.getNumChannels()));
        });
    }))
    {
        stretchBusy = false;
        setStatus("Could not open the waveform editor.");
    }
}

void Editor::presentWaveformEditor(Clip clip, int index, uint64_t revision, TimeRange timeRange, int64_t openingBytes)
{
    const auto origin = std::floor(clip.in * clip.source->rate);
    const auto toFrame = [&](double time) {
        return juce::roundToInt((clip.in + std::clamp(time - clip.start, 0.0, clip.duration())) * clip.source->rate - origin);
    };
    const auto selected = timeRange.valid() ? juce::Range<int>{toFrame(timeRange.start), toFrame(timeRange.end)} : juce::Range<int>{};
    auto content = std::make_unique<WaveformEditorView>(clip, selected, openingBytes);
    const auto view = juce::Component::SafePointer<WaveformEditorView>(content.get());
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto previewRequest = std::make_shared<uint64_t>(0);
    const auto pendingPreview = std::make_shared<std::shared_ptr<std::atomic<bool>>>();
    content->availableMemory = [safe]() -> int64_t { return safe ? safe->session.audioMemoryAvailable() : 0; };
    content->stopPreview = [safe, previewRequest, pendingPreview] {
        if (auto active = std::exchange(*pendingPreview, {})) active->store(true, std::memory_order_relaxed);
        if (safe && *previewRequest != 0 && *previewRequest == safe->soundPreviewRequest) safe->stopSoundPreview();
        *previewRequest = 0;
    };
    content->isPreviewPlaying = [safe, previewRequest] {
        return safe && *previewRequest != 0 && *previewRequest == safe->soundPreviewRequest && safe->session.isPreviewingAudio();
    };
    content->preview = [safe, view, previewRequest, pendingPreview, revision](WaveDraft audio, juce::Range<int> range, int64_t budget) {
        if (auto active = std::exchange(*pendingPreview, {})) active->store(true, std::memory_order_relaxed);
        if (!view) return;
        if (!safe || safe->session.hasRecording() || safe->session.revision() != revision)
        {
            view->previewFinished(false);
            return;
        }
        if (safe->session.isPlaying())
        {
            const auto cursor = safe->session.position();
            safe->session.stop();
            safe->session.seek(cursor);
        }
        safe->stopSoundPreview();
        const auto request = safe->soundPreviewRequest;
        *previewRequest = request;
        const auto rate = safe->session.sampleRate();
        const auto cancelled = std::make_shared<std::atomic<bool>>(false);
        *pendingPreview = cancelled;
        if (!juce::Thread::launch([safe, view, previewRequest, pendingPreview, cancelled, request, revision, rate, budget,
                                   audio = std::move(audio), range] {
            auto rendered = renderWavePreview(audio, range, rate, budget, cancelled.get());
            if (cancelled->load(std::memory_order_relaxed)) return;
            juce::MessageManager::callAsync([safe, view, previewRequest, pendingPreview, cancelled,
                                             request, revision, rendered = std::move(rendered)]() mutable {
                if (!safe || !view || *pendingPreview != cancelled || *previewRequest != request) return;
                pendingPreview->reset();
                if (!view->isShowing() || safe->soundPreviewRequest != request || safe->session.revision() != revision)
                {
                    view->previewFinished(false);
                    return;
                }
                const auto playing = rendered && safe->session.previewAudio(std::move(rendered));
                view->previewFinished(playing);
                view->setStatus(playing ? juce::String{} : juce::String("Could not play the waveform preview."));
            });
        }))
        {
            pendingPreview->reset();
            view->previewFinished(false);
            view->setStatus("Could not start the waveform preview.");
        }
    };
    content->commit = [safe, view, clip, index, revision](WaveDraft audio, int64_t budget) {
        if (!safe || !view) return;
        if (safe->session.revision() != revision || safe->session.hasRecording())
        {
            view->finished("The clip changed. Reopen the Waveform Editor to work on the current clip.");
            return;
        }
        if (!juce::Thread::launch([safe, view, output = clip, index, revision, budget, audio = std::move(audio)]() mutable {
            const auto error = renderWaveDraft(output, audio, budget);
            juce::MessageManager::callAsync([safe, view, output = std::move(output), index, revision, error]() mutable {
                if (!safe || !view || !view->isShowing()) return;
                if (error.isNotEmpty()) { view->finished(error); return; }
                if (!safe->session.installRenderedClips({{index, std::move(output)}}, revision))
                {
                    view->finished("The project could not apply the waveform edit. Check the clip lock and available memory.");
                    return;
                }
                safe->midiEdited();
                safe->setStatus(trf("Waveform edit applied. Use {0} to revert.", {safe->shortcutTooltip("Undo", editUndo)}));
                view->finished({});
            });
        })) view->finished("Could not start the waveform edit.");
    };
    if (openingBytes == 0 && !clip.loop && !clip.compound && !clip.offlineFx)
        content->setPitchEnvelopeAction([safe, clip, index, revision] { if (safe) safe->showClipPitchEnvelope(clip, index, revision); });
    auto* window = createSettingsDialog(std::move(content), *this, tr("Waveform Editor"));
    waveformEditorWindow = window;
    window->setResizable(true, false);
    window->setResizeLimits(736, 420, 2600, 1600);
    window->enterModalState(true, nullptr, true);
    if (view) view->grabKeyboardFocus();
}

void Editor::showSelectionEffects()
{
    const auto project = session.arrangement();
    const auto selection = audioSelection(project);
    if (selection.size() != 1) return;
    const auto& [index, original] = selection.front();
    const TimeRange available {std::max(original.start, bar.range.start), std::min(original.end(), bar.range.end)};
    const auto rate = session.sampleRate();
    const bool replacing = original.hasEditableOfflineChain();
    auto form = std::make_unique<SelectionEffectsView>(pluginCatalog, rate, bar.range.valid() && available.valid(),
                                                       replacing ? original.offlineFx.get() : nullptr);
    const auto view = juce::Component::SafePointer<SelectionEffectsView>(form.get());
    const auto safe = juce::Component::SafePointer<Editor>(this);
    auto previewRequest = std::make_shared<uint64_t>(0);
    form->stopPreview = [safe, previewRequest] {
        const auto request = std::exchange(*previewRequest, 0);
        if (auto* editor = safe.getComponent(); editor && request != 0 && request == editor->soundPreviewRequest)
            editor->stopSoundPreview();
    };
    form->onRender = [safe, view, previewRequest, original, index, available, rate, replacing, revision = project.revision,
                      bpm = project.bpm, meter = project.signature, timing = project.tempoChanges]
                     (SelectionEffectsView::Render mode, bool ranged, std::vector<PluginSlot> effects,
                      std::shared_ptr<std::atomic<bool>> cancelled) {
        auto* editor = safe.getComponent();
        if (!editor || !view) return false;
        if (editor->session.hasRecording() || editor->session.revision() != revision || editor->session.sampleRate() != rate)
        {
            view->setStatus("The project changed. Reopen Selection Effects to try again.");
            return false;
        }
        const auto span = ranged ? available : TimeRange{original.start, original.end()};
        auto clip = replacing ? original.offlineFx->dry : original.section(span.start, span.end, {bpm, meter, timing});
        clip.compound.reset();
        clip.offlineFx.reset();
        const auto settings = mode == SelectionEffectsView::Render::take ?
            std::make_shared<const OfflineFxTake>(OfflineFxTake{clip, studio::captureOfflineFxChain(effects)}) : nullptr;
        if (const auto error = SelectionEffects::prepareChain(effects, rate); error.isNotEmpty())
        {
            view->setStatus(error);
            return false;
        }
        if (mode != SelectionEffectsView::Render::take) editor->stopSoundPreview();
        const auto request = mode == SelectionEffectsView::Render::take ? 0 : editor->soundPreviewRequest;
        *previewRequest = request;
        const auto started = juce::Thread::launch([safe, view, request, index, span, clip, revision, rate, bpm, meter, timing,
                                                   track = original.track, replacing, settings,
                                                   effects = std::move(effects), cancelled, mode,
                                                   budget = editor->session.audioMemoryAvailable()]() mutable {
            std::shared_ptr<AudioSource> rendered;
            auto error = SelectionEffects::render(clip, std::move(effects), {bpm, meter, timing}, rate, budget, *cancelled, rendered);
            if (cancelled->load(std::memory_order_relaxed)) return;
            juce::MessageManager::callAsync([safe, view, request, index, span, track, replacing, settings, revision, mode, cancelled,
                                             rendered = std::move(rendered), error = std::move(error)]() mutable {
                auto* current = safe.getComponent();
                if (!current || !view || !view->isShowing() || cancelled->load(std::memory_order_relaxed)) return;
                if (request != 0 && current->soundPreviewRequest != request)
                {
                    view->complete({}, false);
                    return;
                }
                if (error.isNotEmpty()) { view->complete(error, false); return; }
                if (!rendered || current->session.revision() != revision || current->session.sampleRate() != rendered->rate ||
                    current->session.hasRecording())
                {
                    view->complete("The project changed before the audio edit could be applied.", false);
                    return;
                }
                if (mode == SelectionEffectsView::Render::take)
                {
                    int take = index;
                    const auto applied = replacing ? current->session.replaceProcessedTake(index, std::move(rendered), revision, settings) :
                        current->session.addProcessedTake(index, span, std::move(rendered), revision, take, settings);
                    if (!applied)
                    {
                        view->complete("Could not add the processed take. Check the track's take lanes and available memory.", false);
                        return;
                    }
                    current->timeline.revealTakes(track);
                    current->timeline.select(take, track);
                    current->midiEdited();
                    current->setStatus(replacing ? "Updated the offline FX take." : "Added the processed audio as a take.");
                    view->complete({}, true);
                    return;
                }
                if (current->session.isPlaying() && !current->session.hasRecording()) current->session.togglePlayback();
                const auto playingPreview = current->session.previewAudio(std::move(rendered), false);
                view->complete(playingPreview ? "Playing selection preview." : "Could not preview the selected audio.", false);
            });
        });
        if (!started) view->setStatus("Could not start the audio edit.");
        return started;
    };
    launchRecordingEdit("Apply effects to selection", std::move(form));
}
}
