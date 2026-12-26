#include "Editor.h"
#include "../../Shared/UserWorkspace.h"
#include "../AudioFileFormats.h"
#include "../SamplerRoot.h"
#include "../SamplerView.h"
#include "../SamplerZones.h"

namespace studio::app
{
void Editor::stopSoundPreview()
{
    if (analysisPreviewCancel) analysisPreviewCancel->store(true);
    ++soundPreviewRequest;
    session.previewAudio({});
}

void Editor::previewTrackSound(Track track, std::optional<Clip> source, std::shared_ptr<const MidiPattern> pattern,
                       bool sync, bool preparedPlugins, bool loop,
                       std::function<void(bool)> finished)
{
    if (!preparedPlugins)
    {
        track.instrument.reset();
        track.plugins.clear();
    }
    const auto request = ++soundPreviewRequest;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto project = session.arrangement();
    const auto tempo = project.timing().bpmAtTime(session.position());
    const auto rate = session.sampleRate();
    if (!juce::Thread::launch([safe, request, track = std::move(track), source, rate, tempo, pattern, sync, loop, finished]() mutable {
        auto audio = Session::renderSoundPreview(std::move(track), source, rate, tempo, pattern, loop);
        juce::MessageManager::callAsync([safe, request, audio = std::move(audio), sync, loop, finished] {
            if (auto* editor = safe.getComponent(); editor && request == editor->soundPreviewRequest)
            {
                const auto started = audio && editor->session.previewAudio(std::move(audio), sync, loop);
                if (finished) finished(started);
                else if (!started) editor->setStatus("Could not preview the sound.");
            }
        });
    }))
    {
        if (finished) finished(false);
        else setStatus("Could not preview the sound.");
    }
}

void Editor::launchLiveSoundTool(const char* title, std::unique_ptr<juce::Component> form,
                         std::unique_ptr<juce::DialogWindow>& window)
{
    window.reset();
    window.reset(createSettingsDialog(std::move(form), *this, tr(title)));
    window->setVisible(true);
    window->toFront(true);
}

void Editor::decodeSamplerFile(juce::File file, std::function<void(Editor&, SampleInstrument)> done,
                               std::function<void(Editor&, juce::String)> failed)
{
    const auto safe = juce::Component::SafePointer<Editor>(this);
    if (!juce::Thread::launch([safe, file, done = std::move(done), failed, budget = session.audioMemoryAvailable()] {
        SampleInstrument sample;
        juce::String error;
        try { error = Session::readSampleInstrument(file, budget, sample); }
        catch (const std::exception&) { error = "Could not load the sample."; }
        juce::MessageManager::callAsync([safe, sample = std::move(sample), done, failed, error]() mutable {
            if (auto* editor = safe.getComponent())
            {
                if (error.isEmpty()) done(*editor, std::move(sample));
                else if (failed) failed(*editor, error);
                else editor->setStatus(error);
            }
        });
    }))
    {
        if (failed) failed(*this, "Could not load the sample.");
        else setStatus("Could not load the sample.");
    }
}

void Editor::loadSamplerForTrack(const juce::Uuid& track, const juce::File& file, uint64_t revision)
{
    if (session.hasRecording()) return;
    decodeSamplerFile(file, [track, revision](Editor& editor, SampleInstrument sample) {
        if (!editor.session.setSampleInstrument(track, std::move(sample), revision))
        {
            editor.setStatus("The sample could not be assigned to this track.");
            return;
        }
        editor.midiEdited();
        const auto project = editor.session.arrangement();
        const auto row = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& item) { return item.id == track; });
        if (row != project.tracks.end())
            editor.selectTrack(static_cast<int>(row - project.tracks.begin()));
        editor.showSampler();
    });
}

void Editor::sendClipToSampler()
{
    if (!enabledCommand(editSendToSampler)) return;
    const auto project = session.arrangement();
    const auto clip = project.clips[static_cast<size_t>(timeline.selected)];
    const auto safe = juce::Component::SafePointer<Editor>(this);
    stretchBusy = true;
    setStatus("Preparing sample...");
    previewWorker.addJob([safe, clip, rate = session.sampleRate(), budget = session.audioMemoryAvailable(),
                          bpm = project.bpm, meter = project.signature, map = project.tempoChanges,
                          revision = project.revision, projectPath = projectFile]() mutable {
        SampleInstrument sample;
        const auto error = Session::renderSamplerClip(clip, rate, budget, {bpm, meter, std::move(map)}, sample);
        const auto detectedRoot = error.isEmpty() ? estimateSamplerRoot(sample) : std::nullopt;
        if (detectedRoot) sample.root = *detectedRoot;
        juce::MessageManager::callAsync([safe, sample = std::move(sample), detectedRoot, error, revision, projectPath,
                                          name = clip.displayName().substring(0, 108)]() mutable {
            auto* editor = safe.getComponent();
            if (!editor) return;
            editor->stretchBusy = false;
            if (editor->projectOpenJob || editor->projectFile != projectPath || editor->session.revision() != revision)
                return editor->setStatus("The project changed before the sampler track could be added.");
            if (error.isNotEmpty()) return editor->setStatus(error);
            Arrangement copy;
            auto& track = copy.tracks.emplace_back();
            track.name = (name + " " + tr("Sampler")).substring(0, 120);
            track.isMidi = true;
            track.badge = TrackBadge::sample;
            track.sampleInstrument = std::move(sample);
            std::vector<juce::Uuid> added;
            if (const auto failure = editor->session.pasteTracks(std::move(copy), {}, added); failure.isNotEmpty())
                return editor->setStatus(failure);
            editor->midiEdited();
            editor->selectTrack(editor->trackIndex(added.front()));
            editor->showSampler(detectedRoot, true);
        });
    });
}

void Editor::showSampler(std::optional<int> detectedRoot, bool analysedClip)
{
    const auto track = selectedTrackData();
    if (!track || !track->isMidi || track->frozen || track->editLock != EditLock::none ||
        projectOpenJob || session.hasRecording()) return;
    auto formSample = track->sampleInstrument;
    if (formSample && formSample->padBank) return showSamplerPads();
    if (formSample && formSample->keyboard)
    {
        const auto* zone = singleChromaticZone(*formSample);
        if (!zone || formSample->keyboard->envelope != SamplerEnvelope{})
            return showSamplerKeyboardMap(*track, formSample);
        formSample = SampleInstrument{zone->source, zone->in, zone->out, zone->root};
    }
    auto form = std::make_unique<SamplerView>(formSample, detectedRoot, analysedClip);
    const auto safeView = juce::Component::SafePointer<SamplerView>(form.get());
    const auto safe = juce::Component::SafePointer<Editor>(this);
    form->openKeyboard = [safe, safeView, opening = *track, revision = session.revision()](SampleInstrument sample, juce::StringArray files) {
        juce::MessageManager::callAsync([safe, safeView, opening, revision, sample = std::move(sample), files = std::move(files)] {
            auto* editor = safe.getComponent();
            const auto* view = safeView.getComponent();
            if (!editor || !view || !view->isShowing()) return;
            if (editor->session.revision() != revision)
            {
                editor->setStatus("The sampler track changed. Reopen the sampler to edit it.");
                return;
            }
            editor->showSamplerKeyboardMap(opening, sample, files);
        });
    };
    form->loadFile = [safe, safeView](juce::File file) {
        auto* editor = safe.getComponent();
        auto* view = safeView.getComponent();
        if (editor && view)
            editor->decodeSamplerFile(std::move(file), [safeView, request = ++view->loadRequest](Editor&, SampleInstrument sample) {
                if (auto* current = safeView.getComponent(); current && current->loadRequest == request)
                    current->setSample(std::move(sample));
            });
    };
    form->choose = [safe, safeView] {
        if (auto* editor = safe.getComponent())
            editor->choosePath("Load sample", userWorkspace::folder(userWorkspace::samples), AudioFileFormats::fileFilter(),
                juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [safeView](Editor&, const juce::File& file) {
                    if (auto* view = safeView.getComponent(); view && view->loadFile) view->loadFile(file);
                });
    };
    form->commit = [safe, id = track->id, revision = session.revision()](SampleInstrument sample) {
        auto* editor = safe.getComponent();
        if (!editor || !editor->session.setSampleInstrument(id, std::move(sample), revision))
            return false;
        editor->midiEdited();
        return true;
    };
    form->audition = [safe, track = *track](SampleInstrument sample, int note) {
        if (auto* editor = safe.getComponent())
            editor->previewSamplerNote(track, std::move(sample), note);
    };
    form->acceptClip = [safe](const juce::DragAndDropTarget::SourceDetails& details) -> std::optional<SampleInstrument> {
        const auto* editor = safe.getComponent();
        if (!editor || details.sourceComponent.get() != &editor->timeline || editor->session.hasRecording())
            return std::nullopt;
        auto sample = editor->timeline.samplerDragSample;
        return sample.valid() ? std::optional{std::move(sample)} : std::nullopt;
    };
    launchLiveSoundTool("Sampler", std::move(form), samplerWindow);
}
}
