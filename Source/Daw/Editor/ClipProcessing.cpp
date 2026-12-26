#include "Editor.h"
#include "../ClipProcessView.h"
#include "../NotePitchView.h"
#include "../PerformanceTempoView.h"
#include "../PitchDetailView.h"
#include "../RecordingEditDialog.h"
#include "../SoundToolViews.h"
#include "../TakeAlignmentView.h"
#include "../WarpMarkersView.h"

namespace studio::app
{
void Editor::showAudioTranspose()
{
    const auto project = session.arrangement();
    promptText("Transpose audio", "Semitones (-24 to +24)", "0", 3, "-+0123456789",
        [safe = juce::Component::SafePointer<Editor>(this), edits = audioSelection(project), revision = project.revision]
        (juce::String value) mutable {
            auto* editor = safe.getComponent();
            if (!editor) return;
            const auto semitones = parseInteger(value, -24, 24);
            if (!semitones)
            {
                editor->setStatus("Choose a shift between -24 and +24 semitones.");
                return;
            }
            editor->startClipRender(std::move(edits), revision, "Transposing audio...",
                [shift = *semitones](Clip& clip, int64_t budget) {
                    if (shift == 0) return juce::String{};
                    return renderClipProcesses(clip, {{ClipProcessKind::transpose, true, clip.in, clip.out, static_cast<float>(shift)}}, budget, true);
                });
        });
}

std::optional<int> Editor::parseInteger(juce::String value, int minimum, int maximum)
{
    const auto digits = value.startsWithChar('-') || value.startsWithChar('+') ? value.substring(1) : value;
    const auto number = digits.getIntValue() * (value.startsWithChar('-') ? -1 : 1);
    if (digits.isEmpty() || !digits.containsOnly("0123456789") || !juce::isPositiveAndBelow(number - minimum, maximum - minimum + 1))
        return {};
    return number;
}

void Editor::showPitchCorrection()
{
    const auto project = session.arrangement();
    promptText("Pitch correction", "Strength (%)", "75", 3, "0123456789",
        [safe = juce::Component::SafePointer<Editor>(this), edits = audioSelection(project), bpm = project.bpm,
         meter = project.signature, changes = project.tempoChanges, revision = project.revision](juce::String value) mutable {
            auto* editor = safe.getComponent();
            if (!editor) return;
            const auto amount = parseInteger(value, 1, 100);
            if (!amount)
            {
                editor->setStatus("Choose a pitch correction strength above 0% and up to 100%.");
                return;
            }
            editor->startClipRender(std::move(edits), revision, "Correcting pitch...",
                [bpm, meter, changes = std::move(changes), strength = *amount / 100.0](Clip& clip, int64_t budget) {
                    return Session::renderCorrectedClip(clip, {bpm, meter, changes}, strength, budget);
                });
        });
}

void Editor::showPitchDetail()
{
    const auto project = session.arrangement();
    auto edits = audioSelection(project);
    if (edits.empty()) return;
    const auto range = project.range;
    const auto hasRange = range.valid() && std::any_of(edits.begin(), edits.end(), [&](const auto& item) {
        return item.second.start < range.end && item.second.end() > range.start;
    });
    auto form = std::make_unique<PitchDetailView>(hasRange);
    const auto view = juce::Component::SafePointer<PitchDetailView>(form.get());
    form->submit = [safe = juce::Component::SafePointer<Editor>(this), view, edits = std::move(edits), bpm = project.bpm,
                    meter = project.signature, changes = project.tempoChanges, range, revision = project.revision](PitchDetail settings, bool ruler) mutable {
        auto* editor = safe.getComponent();
        if (!editor || !view) return false;
        if (editor->session.revision() != revision || editor->session.hasRecording() || editor->stretchBusy)
        {
            view->setStatus("The project changed before the audio edit could be applied.");
            return false;
        }
        if (ruler)
            std::erase_if(edits, [&](const auto& item) { return item.second.start >= range.end || item.second.end() <= range.start; });
        editor->startClipRender(std::move(edits), revision, "Correcting pitch...",
            [bpm, meter, changes = std::move(changes), settings, region = ruler ? std::optional{range} : std::nullopt](Clip& clip, int64_t budget) {
                return Session::renderDetailedPitch(clip, {bpm, meter, changes}, settings, budget, region);
            });
        return true;
    };
    launchRecordingEdit("Pitch detail", std::move(form));
}

void Editor::showWarpMarkers()
{
    const auto project = session.arrangement();
    auto edits = audioSelection(project);
    if (edits.size() != 1) return;
    const auto clip = edits.front().second;
    if (clip.source->disk)
    {
        setStatus("Bounce a shorter range before adding warp markers.");
        return;
    }
    auto form = std::make_unique<WarpMarkersView>(clip);
    const auto safeForm = juce::Component::SafePointer<WarpMarkersView>(form.get());
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this), revision = project.revision, edits = std::move(edits)]
                    (std::vector<WarpPoint> points) mutable {
        if (auto* editor = safe.getComponent())
            editor->startClipRender(std::move(edits), revision, "Warping audio...",
                [points = std::move(points)](Clip& item, int64_t budget) { return Session::renderWarpedClip(item, points, budget); });
    };
    launchRecordingEdit("Warp markers", std::move(form));
    juce::Thread::launch([clip, safeForm] {
        try
        {
            auto found = Session::detectTransients(clip);
            juce::MessageManager::callAsync([safeForm, found = std::move(found)]() mutable {
                if (auto* view = safeForm.getComponent()) view->setTransients(std::move(found));
            });
        }
        catch (const std::bad_alloc&) {}
    });
}

void Editor::showSliceTransients()
{
    if (!enabledCommand(editSliceTransients)) return;
    const auto project = session.arrangement();
    const auto index = timeline.selected;
    const auto clip = project.clips[static_cast<size_t>(index)];
    auto form = std::make_unique<RecordingEditDialog>("Slice at transients", "Split the clip at detected attacks, leaving the source audio intact.",
        "Minimum spacing (ms)", "45", 4, "0123456789");
    form->onSubmit = [safe = juce::Component::SafePointer<Editor>(this), clip, index, revision = project.revision]
        (const juce::String& input, int, juce::String) -> juce::String {
            auto* editor = safe.getComponent();
            const auto gap = parseInteger(input, 5, 2000);
            if (!gap) return "Choose 5 to 2000 ms between transients.";
            if (!editor || editor->session.revision() != revision || editor->session.hasRecording() || editor->stretchBusy)
                return "The clip changed before it could be sliced.";
            editor->stretchBusy = true;
            editor->setStatus("Detecting transients...");
            if (juce::Thread::launch([safe, clip, index, revision, minimum = *gap / 1000.0] {
                    std::vector<double> cuts;
                    bool memoryError = false;
                    try { cuts = Session::detectTransients(clip, minimum, true); }
                    catch (const std::bad_alloc&) { memoryError = true; }
                    juce::MessageManager::callAsync([safe, track = clip.track, index, revision, cuts = std::move(cuts), memoryError] {
                        auto* current = safe.getComponent();
                        if (!current) return;
                        current->stretchBusy = false;
                        std::vector<int> pieces;
                        if (memoryError) current->setStatus("Could not allocate audio for this edit.");
                        else if (cuts.empty()) current->setStatus("No transients were detected.");
                        else if (!current->session.sliceAudioAtOffsets(index, cuts, revision, pieces))
                            current->setStatus("Could not split the clip at the detected transients.");
                        else
                        {
                            current->timeline.selectMany(pieces, track);
                            current->midiEdited();
                            current->setStatus(trf("Created {0} audio slices.", {juce::String(static_cast<int>(pieces.size()))}));
                        }
                    });
                })) return {};
            editor->stretchBusy = false;
            return "Could not start the audio edit.";
        };
    launchRecordingEdit("Slice at transients", std::move(form));
}

void Editor::auditionClipEdit(juce::Component::SafePointer<SoundToolView> view, const std::shared_ptr<uint64_t>& owner,
                      Clip clip, uint64_t revision, AudioEdit render, std::optional<Clip> guide)
{
    if (!view || session.hasRecording() || session.revision() != revision) return;
    const auto token = ++soundPreviewRequest;
    *owner = token;
    view->setStatus("Preparing audio preview...");
    const auto rate = session.sampleRate();
    const auto budget = session.audioMemoryAvailable();
    const juce::Component::SafePointer<Editor> safe(this);
    if (!juce::Thread::launch([safe, view, token, revision, clip = std::move(clip), guide = std::move(guide),
                              rate, budget, render = std::move(render)]() mutable {
        juce::String error;
        std::shared_ptr<const AudioSource> audio;
        try
        {
            if (render) error = render(clip, budget);
            if (error.isEmpty())
            {
                const auto from = guide ? std::max(clip.start, guide->start) : clip.start;
                audio = Session::renderPerformanceTempoPreview(clip, from, {120, {4, 4}, {}}, rate, {0, 0, false});
                if (audio && guide)
                {
                    auto combined = std::make_shared<AudioSource>();
                    combined->rate = rate;
                    combined->samples.makeCopyOf(audio->samples);
                    combined->samples.applyGain(0.5f);
                    const auto comparison = Session::renderPerformanceTempoPreview(*guide, from, {120, {4, 4}, {}}, rate, {0, 0, false});
                    if (comparison)
                        for (int channel = 0; channel < 2; ++channel)
                            combined->samples.addFrom(channel, 0, comparison->samples, channel, 0,
                                std::min(combined->samples.getNumSamples(), comparison->samples.getNumSamples()), 0.5f);
                    audio = std::move(combined);
                }
            }
        }
        catch (const std::bad_alloc&) { error = "Could not allocate audio for this edit."; }
        juce::MessageManager::callAsync([safe, view, token, revision, audio = std::move(audio), error] {
            if (!safe || !view || safe->soundPreviewRequest != token || safe->session.revision() != revision) return;
            if (error.isNotEmpty()) view->setStatus(error);
            else view->setStatus(audio && safe->session.previewAudio(audio) ? juce::String{} : juce::String("Could not play the audio preview."));
        });
    })) view->setStatus("Could not start the audio preview.");
}

void Editor::showClipProcessHistory()
{
    if (!enabledCommand(editClipProcessHistory)) return;
    const auto project = session.arrangement();
    const auto index = timeline.selected;
    const auto clip = project.clips[static_cast<size_t>(index)];
    auto form = std::make_unique<ClipProcessView>(clip);
    const juce::Component::SafePointer<SoundToolView> view(form.get());
    const juce::Component::SafePointer<Editor> safe(this);
    const auto request = std::make_shared<uint64_t>(0);
    form->audition = [safe, view, clip, request, revision = project.revision](std::vector<ClipProcessStep> steps) {
        if (safe) safe->auditionClipEdit(view, request, clip, revision, [steps = std::move(steps)](Clip& preview, int64_t budget) {
            return renderClipProcesses(preview, steps, budget);
        });
    };
    form->stopPreview = [safe, request] { if (safe && *request && *request == safe->soundPreviewRequest) safe->stopSoundPreview(); };
    form->submit = [safe, view, clip, index, revision = project.revision](std::vector<ClipProcessStep> steps) {
        if (!safe || !view || safe->session.revision() != revision || !safe->enabledCommand(editClipProcessHistory)) return false;
        safe->startClipRender({{index, clip}}, revision, "Rebuilding clip audio...", [steps = std::move(steps)](Clip& target, int64_t budget) {
            return renderClipProcesses(target, steps, budget);
        });
        return true;
    };
    auto* window = launchSettingsDialog(std::move(form), *this, tr("Clip processing history"));
    window->setComponentID("clip-process-history-window");
}

void Editor::showNotePitch()
{
    if (!enabledCommand(editNotePitch)) return;
    const auto project = session.arrangement();
    const auto index = timeline.selected;
    const auto clip = project.clips[static_cast<size_t>(index)];
    auto form = std::make_unique<NotePitchView>(clip);
    const juce::Component::SafePointer<NotePitchView> noteView(form.get());
    const juce::Component::SafePointer<SoundToolView> view(form.get());
    const juce::Component::SafePointer<Editor> safe(this);
    const auto request = std::make_shared<uint64_t>(0);
    form->audition = [safe, view, clip, request, revision = project.revision](std::vector<ClipProcessStep> steps) {
        if (safe) safe->auditionClipEdit(view, request, clip, revision, [steps = std::move(steps)](Clip& preview, int64_t budget) {
            return steps.empty() ? juce::String{} : renderClipProcesses(preview, steps, budget, true);
        });
    };
    form->stopPreview = [safe, request] { if (safe && *request && *request == safe->soundPreviewRequest) safe->stopSoundPreview(); };
    form->submit = [safe, view, clip, index, revision = project.revision](std::vector<ClipProcessStep> steps) {
        if (!safe || !view || safe->session.revision() != revision || !safe->enabledCommand(editNotePitch) || steps.empty()) return false;
        const auto count = clip.hasProcessHistory() ? clip.processHistory->steps.size() : 0;
        if (count + steps.size() > ClipProcessHistory::limit)
        {
            view->setStatus("A clip can store up to 128 processing steps.");
            return false;
        }
        safe->startClipRender({{index, clip}}, revision, "Rendering note pitch...", [steps = std::move(steps)](Clip& target, int64_t budget) {
            return renderClipProcesses(target, steps, budget, true);
        });
        return true;
    };
    const auto cancel = form->cancelled;
    auto* window = launchSettingsDialog(std::move(form), *this, tr("Edit note pitch"));
    window->setComponentID("note-pitch-window");
    if (!juce::Thread::launch([noteView, clip, cancel] {
        std::vector<EditablePitchNote> detected;
        juce::String error;
        try { error = detectEditablePitchNotes(clip, detected, cancel.get()); }
        catch (const std::bad_alloc&) { error = "Could not allocate audio for this edit."; }
        if (cancel->load(std::memory_order_relaxed)) return;
        juce::MessageManager::callAsync([noteView, notes = std::move(detected), error]() mutable {
            if (!noteView) return;
            if (error.isNotEmpty()) noteView->setDetectionError(error);
            else noteView->setNotes(std::move(notes));
        });
    }) && noteView) noteView->setDetectionError("Could not start note detection.");
}

void Editor::showTakeAlignment()
{
    if (!enabledCommand(editAlignTakes)) return;
    const auto project = session.arrangement();
    const auto selected = audioSelection(project);
    auto form = std::make_unique<TakeAlignmentView>(selected[0].second, selected[1].second, selected[0].first != timeline.selected);
    const juce::Component::SafePointer<SoundToolView> view(form.get());
    const juce::Component::SafePointer<Editor> safe(this);
    const auto request = std::make_shared<uint64_t>(0);
    const auto align = [selected](int index, double window, double strength) -> AudioEdit {
        return [guide = selected[static_cast<size_t>(index)].second, window, strength](Clip& target, int64_t budget) {
            std::vector<WarpPoint> points;
            if (const auto error = alignTakeAttacks(guide, target, window, strength, points); error.isNotEmpty()) return error;
            return Session::renderWarpedClip(target, points, budget);
        };
    };
    form->preview = [safe, view, request, selected, align, revision = project.revision](int index, double window, double strength, bool raw) {
        if (safe) safe->auditionClipEdit(view, request, selected[static_cast<size_t>(1 - index)].second, revision,
                                        raw ? AudioEdit{} : align(index, window, strength), selected[static_cast<size_t>(index)].second);
    };
    form->stopPreview = [safe, request] { if (safe && *request && *request == safe->soundPreviewRequest) safe->stopSoundPreview(); };
    form->submit = [safe, selected, align, revision = project.revision](int index, double window, double strength) {
        if (!safe || safe->session.revision() != revision || !safe->enabledCommand(editAlignTakes)) return false;
        safe->startClipRender({selected[static_cast<size_t>(1 - index)]}, revision, "Aligning audio takes...", align(index, window, strength));
        return true;
    };
    launchRecordingEdit("Align audio takes", std::move(form));
}

void Editor::showPerformanceTempo()
{
    if (!enabledCommand(editPerformanceTempo)) return;
    const auto project = session.arrangement();
    const auto target = recordingToolTarget(project, false);
    if (!target) return;
    const auto clip = project.clips[static_cast<size_t>(*target)];
    auto form = std::make_unique<PerformanceTempoView>(clip, project.timing());
    const juce::Component::SafePointer<PerformanceTempoView> view(form.get());
    const juce::Component::SafePointer<Editor> safe(this);
    const auto preview = std::make_shared<uint64_t>(0);
    form->stopPreview = [safe, preview] {
        if (auto* editor = safe.getComponent(); editor && *preview && *preview == editor->soundPreviewRequest)
            editor->stopSoundPreview();
    };
    form->onPreview = [safe, view, preview, clip, bpm = project.bpm, meter = project.signature,
                       revision = project.revision](std::vector<TempoChange> map, double from) {
        auto* editor = safe.getComponent();
        if (!editor || !view || editor->session.hasRecording() || editor->session.revision() != revision) return;
        const auto token = ++editor->soundPreviewRequest;
        *preview = token;
        view->setStatus("Preparing audio preview...");
        const auto rate = editor->session.sampleRate();
        const auto click = editor->session.getClickSettings();
        if (!juce::Thread::launch([safe, view, token, revision, clip, bpm, meter, map = std::move(map), from, rate, click] {
            auto audio = Session::renderPerformanceTempoPreview(clip, from, TempoMap{bpm, meter, map}, rate, click);
            juce::MessageManager::callAsync([safe, view, token, revision, audio = std::move(audio)] {
                auto* owner = safe.getComponent();
                if (!owner || !view || owner->soundPreviewRequest != token || owner->session.revision() != revision) return;
                view->setStatus(audio && owner->session.previewAudio(audio) ? juce::String{} : juce::String("Could not play the audio preview."));
            });
        })) view->setStatus("Could not start the audio preview.");
    };
    form->onApply = [safe, view, index = *target, revision = project.revision](std::span<const PerformanceDownbeat> anchors) {
        if (!safe || !view) return false;
        const auto error = safe->session.applyPerformanceTempo(index, revision, anchors);
        if (error.isNotEmpty())
        {
            view->setStatus(error);
            return false;
        }
        safe->midiEdited();
        return true;
    };
    launchRecordingEdit("Tempo from performance", std::move(form));
}
}
