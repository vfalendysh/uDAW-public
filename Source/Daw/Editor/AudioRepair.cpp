#include "Editor.h"
#include "../AudioRepair.h"
#include "../ClipProcessRender.h"
#include "../EditLockChecks.h"
#include "../RecordingToolsView.h"
#include "../RemoveSilenceView.h"
#include "../SpectralRepairView.h"

namespace studio::app
{
std::optional<std::pair<int, TimeRange>> Editor::waveformRepairTarget(const Arrangement& project) const
{
    const auto acrossTrack = timeline.hasEditRange();
    const auto range = acrossTrack ? timeline.editRange : bar.range;
    if (!range.valid()) return {};
    const auto editable = [&](const Clip& clip) {
        return !project.tracks[static_cast<size_t>(clip.track)].frozen && !studio::lockedClip(project, clip, false);
    };
    if (!acrossTrack)
    {
        if (timeline.selection().size() == 1 && juce::isPositiveAndBelow(timeline.selected, static_cast<int>(project.clips.size())) &&
            editable(project.clips[static_cast<size_t>(timeline.selected)])) return std::pair{timeline.selected, range};
        return {};
    }
    if (timeline.rangeTracks.size() != 1) return {};
    int found = -1;
    for (size_t i = 0; i < project.clips.size(); ++i)
    {
        const auto& clip = project.clips[i];
        if (clip.lane != 0 || project.tracks[static_cast<size_t>(clip.track)].id != timeline.rangeTracks.front() ||
            range.start < clip.start || range.end > clip.end()) continue;
        if (found >= 0 || !editable(clip)) return {};
        found = static_cast<int>(i);
    }
    if (found >= 0) return std::pair{found, range};
    return {};
}

void Editor::repairWaveform()
{
    const auto project = session.arrangement();
    if (const auto target = waveformRepairTarget(project); target && !stretchBusy && !session.hasRecording())
    {
        const auto [index, range] = *target;
        startClipRender({{index, project.clips[static_cast<size_t>(index)]}}, project.revision, "Repairing waveform...",
                        [range](Clip& clip, int64_t remaining) { return studio::repairShortAudioRegion(clip, range, remaining); });
    }
}

std::optional<std::pair<int, TimeRange>> Editor::spectralRepairTarget(const Arrangement& project) const
{
    auto target = waveformRepairTarget(project);
    if (!target) return {};
    const auto& clip = project.clips[static_cast<size_t>(target->first)];
    if (!clip.validSourceBounds() || clip.loop || clip.compound || target->second.start < clip.start || target->second.end > clip.end() ||
        clip.source->rate <= 80) return {};
    return target;
}

std::optional<int> Editor::recordingToolTarget(const Arrangement& project, bool editing) const
{
    if (editing && timeline.hasEditRange())
    {
        if (const auto range = spectralRepairTarget(project)) return range->first;
        return {};
    }
    const auto index = timeline.selected;
    if (timeline.selection().size() != 1 || !juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size())))
        return {};
    const auto& clip = project.clips[static_cast<size_t>(index)];
    if (!clip.validSourceBounds() || clip.loop || clip.compound) return {};
    if (editing && (project.tracks[static_cast<size_t>(clip.track)].frozen || studio::lockedClip(project, clip, false))) return {};
    return index;
}

void Editor::showRecordingCleanup()
{
    if (!enabledCommand(editRecordingCleanup)) return;
    const auto project = session.arrangement();
    const auto target = recordingToolTarget(project, true);
    if (!target) return;
    const auto index = *target;
    const auto clip = project.clips[static_cast<size_t>(index)];
    const auto range = timeline.hasEditRange() ? timeline.editRange : bar.range;
    const auto quiet = range.valid() && range.start >= clip.start && range.end <= clip.end()
        ? TimeRange{range.start - clip.start, range.end - clip.start} : TimeRange{};
    auto form = std::make_unique<RecordingCleanupView>(clip.duration(), quiet);
    const juce::Component::SafePointer<RecordingCleanupView> view(form.get());
    const juce::Component::SafePointer<Editor> safe(this);
    const auto preview = std::make_shared<uint64_t>(0);
    form->audition = [safe, view, preview, clip](CleanupSettings settings, bool cleaned) {
        auto* editor = safe.getComponent();
        if (!editor || !view || editor->session.hasRecording()) return;
        if (!cleaned) settings = {0, 0, 0, 0, false};
        const auto token = ++editor->soundPreviewRequest;
        *preview = token;
        view->setStatus("Preparing audio preview...");
        const auto budget = editor->session.audioMemoryAvailable();
        const auto rate = editor->session.sampleRate();
        if (!juce::Thread::launch([safe, view, token, clip, settings, budget, rate] {
            juce::String error;
            std::shared_ptr<const AudioSource> source;
            try { error = previewRecordingCleanup(clip, settings, rate, budget, source); }
            catch (const std::bad_alloc&) { error = "Could not allocate audio for this edit."; }
            juce::MessageManager::callAsync([safe, view, token, source = std::move(source), error] {
                auto* owner = safe.getComponent();
                if (!owner || !view || owner->soundPreviewRequest != token) return;
                if (error.isNotEmpty()) view->setStatus(error);
                else view->setStatus(owner->session.previewAudio(source) ? juce::String{} : juce::String("Could not play the audio preview."));
            });
        })) view->setStatus("Could not start the audio preview.");
    };
    form->stopPreview = [safe, preview] {
        if (auto* editor = safe.getComponent(); editor && *preview && *preview == editor->soundPreviewRequest) editor->stopSoundPreview();
    };
    form->submit = [safe, view, index, clip, revision = project.revision](CleanupSettings settings) {
        auto* editor = safe.getComponent();
        if (!editor || editor->stretchBusy || editor->session.hasRecording() || editor->session.revision() != revision)
        {
            if (view) view->setStatus("The clip changed before the edit could be applied.");
            return false;
        }
        editor->startClipRender({{index, clip}}, revision, "Cleaning recording...",
            [settings](Clip& candidate, int64_t budget) {
                return renderClipProcesses(candidate, {cleanupStep(candidate, settings)}, budget, true);
            });
        return true;
    };
    launchRecordingEdit("Recording cleanup", std::move(form));
}

bool Editor::canRestoreSpectralSource(const Clip& clip)
{
    if (clip.offlineFx && clip.offlineFx->beforeEdit && !clip.loop && !clip.compound) return true;
    if (!clip.offlineFx || !clip.offlineFx->chain.empty() || clip.loop || clip.compound ||
        !(clip.source->name.endsWith(" (Spectral repair)") || clip.source->name.endsWith(" (Pitch Corrected)") ||
          clip.source->name.endsWith(" (Cleaned)"))) return false;
    const auto& dry = clip.offlineFx->dry.source;
    return dry && clip.source->rate == dry->rate && clip.source->samples.getNumSamples() == dry->samples.getNumSamples();
}

void Editor::restoreSpectralSource()
{
    if (!enabledCommand(editRestoreSpectralSource)) return;
    const auto index = timeline.selected;
    auto clip = session.snapshot()[static_cast<size_t>(index)];
    if (clip.offlineFx->beforeEdit)
    {
        auto restored = std::make_shared<OfflineFxTake>(*clip.offlineFx);
        clip.source = std::exchange(restored->beforeEdit, {});
        clip.offlineFx = std::move(restored);
    }
    else
    {
        clip.source = clip.offlineFx->dry.source;
        clip.processHistory = clip.offlineFx->dry.processHistory;
        clip.offlineFx.reset();
    }
    if (!clip.hasProcessHistory()) clip.processHistory.reset();
    if (session.editClips({{index, std::move(clip)}}))
    {
        midiEdited();
        setStatus("Restored original clip audio.");
    }
}

void Editor::showSpectralRepair()
{
    if (!enabledCommand(editRepairSpectrum)) return;
    const auto project = session.arrangement();
    const auto target = spectralRepairTarget(project);
    if (!target) return;
    const auto [index, range] = *target;
    const auto clip = project.clips[static_cast<size_t>(index)];
    auto form = std::make_unique<SpectralRepairView>(range, clip.source->rate);
    const juce::Component::SafePointer<SpectralRepairView> view(form.get());
    const juce::Component::SafePointer<Editor> safe(this);
    const auto preview = std::make_shared<uint64_t>(0);
    form->audition = [safe, view, preview, clip](TimeRange selected, SpectralBand band, bool removed) {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.hasRecording()) return;
        const auto token = ++editor->soundPreviewRequest;
        *preview = token;
        if (view) view->setStatus("Preparing spectral preview...");
        const auto budget = editor->session.audioMemoryAvailable();
        const auto rate = editor->session.sampleRate();
        if (!juce::Thread::launch([safe, view, token, clip, selected, band, removed, budget, rate] {
            auto audio = previewSpectralRepair(clip, selected, band, budget, removed, rate);
            juce::MessageManager::callAsync([safe, view, token, audio = std::move(audio)] {
                auto* editor = safe.getComponent();
                if (!editor || !view || editor->soundPreviewRequest != token) return;
                const auto playing = audio && editor->session.previewAudio(audio);
                view->setStatus(playing ? juce::String{} : juce::String("Could not preview the spectral repair."));
            });
        }) && view) view->setStatus("Could not preview the spectral repair.");
    };
    form->stopPreview = [safe, preview] {
        if (auto* editor = safe.getComponent(); editor && *preview != 0 && *preview == editor->soundPreviewRequest)
            editor->stopSoundPreview();
    };
    form->submit = [safe, view, index, clip, revision = project.revision](TimeRange selected, SpectralBand band) {
        auto* editor = safe.getComponent();
        if (!editor || editor->stretchBusy || editor->session.hasRecording() || editor->session.revision() != revision)
        {
            if (view) view->setStatus("The clip changed before the edit could be applied.");
            return false;
        }
        editor->startClipRender({{index, clip}}, revision, "Repairing the spectrum...",
            [selected, band](Clip& result, int64_t available) { return attenuateSpectrum(result, selected, band, available); });
        return true;
    };
    launchRecordingEdit("Spectral repair", std::move(form));
    if (!juce::Thread::launch([view, clip, range] {
        juce::Image plot;
        try { plot = spectralImage(clip, range); }
        catch (const std::bad_alloc&) {}
        juce::MessageManager::callAsync([view, plot = std::move(plot)] { if (view) view->showImage(plot); });
    }) && view) view->setStatus("Could not display the spectrogram.");
}

void Editor::showRemoveSilence()
{
    const auto project = session.arrangement();
    const auto selection = audioSelection(project);
    if (selection.size() != 1) return;
    const auto& [index, clip] = selection.front();
    if (clip.loop)
    {
        setStatus("Bake the audio loop before processing its samples.");
        return;
    }
    auto form = std::make_unique<RemoveSilenceView>();
    const auto view = juce::Component::SafePointer<RemoveSilenceView>(form.get());
    form->onApply = [safe = juce::Component::SafePointer<Editor>(this), view, index, track = clip.track,
                     revision = project.revision](const std::vector<TimeRange>& keep) {
        auto* editor = safe.getComponent();
        if (!editor || !view) return false;
        if (keep.size() > 4096)
        {
            view->setStatus("Increase the minimum gap to create fewer clips.");
            return false;
        }
        int first = -1;
        if (!editor->session.removeSilence(index, keep, revision, first))
        {
            view->setStatus("The clip changed before the edit could be applied.");
            return false;
        }
        editor->timeline.select(first, track);
        editor->midiEdited();
        editor->setStatus("Removed silent passages.");
        return true;
    };
    launchRecordingEdit("Remove silence", std::move(form));
    if (!juce::Thread::launch([view, clip] {
        SilenceScan scan;
        try { scan = SilenceScan::measure(clip); }
        catch (const std::bad_alloc&) {}
        juce::MessageManager::callAsync([view, scan = std::move(scan)]() mutable {
            if (view) view->setScan(std::move(scan));
        });
    }) && view)
        view->setScan({});
}
}
