#include "Editor.h"
#include "../SamplerKeyboardView.h"
#include "../SamplerRoot.h"

namespace studio::app
{
void Editor::previewSamplerNote(const Track& track, SampleInstrument sample, int note)
{
    if (note < 0)
    {
        stopSoundPreview();
        return;
    }
    auto patch = track;
    patch.instrument.reset();
    patch.synth.reset();
    patch.drumKit = false;
    patch.sampleInstrument = std::move(sample);
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 2;
    pattern->notes.push_back({0, 1.9, note, 110, 1});
    previewTrackSound(std::move(patch), {}, std::move(pattern));
}

void Editor::showSamplerKeyboardMap(const Track& track, const std::optional<SampleInstrument>& sample,
                                    const juce::StringArray& files)
{
    if (projectOpenJob || session.hasRecording() || !track.isMidi || track.frozen || track.editLock != EditLock::none)
        return;
    if (files.size() > SamplerKeyboardMap::maxZones)
    {
        setStatus("The keyboard map supports up to 128 samples.");
        return;
    }
    auto form = std::make_unique<SamplerKeyboardView>(sample);
    auto* view = form.get();
    const auto safeView = juce::Component::SafePointer<SamplerKeyboardView>(view);
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto revision = session.revision();
    form->commit = [safe, id = track.id, revision](SampleInstrument patch) {
        auto* editor = safe.getComponent();
        if (!editor || editor->projectOpenJob || !editor->session.setSampleInstrument(id, std::move(patch), revision))
            return false;
        editor->stopSoundPreview();
        editor->midiEdited();
        return true;
    };
    form->audition = [safe, track](SampleInstrument patch, int note) {
        if (auto* editor = safe.getComponent())
            editor->previewSamplerNote(track, std::move(patch), note);
    };
    form->loadFiles = [safe, safeView](juce::StringArray paths, std::optional<size_t> relink) {
        auto* editor = safe.getComponent();
        auto* current = safeView.getComponent();
        if (!editor || !current) return;
        const auto request = ++current->mediaRequest;
        const auto budget = editor->session.audioMemoryAvailable();
        if (!juce::Thread::launch([safe, safeView, request, paths = std::move(paths), relink, budget] {
            std::vector<SampleInstrument> samples;
            juce::String error;
            try
            {
                auto available = budget;
                for (const auto& path : paths)
                {
                    SampleInstrument decoded;
                    error = Session::readSampleInstrument(juce::File(path), available, decoded);
                    if (error.isNotEmpty()) break;
                    const auto& audio = *decoded.source;
                    available -= static_cast<int64_t>(audio.channels()) * audio.frameCount() * static_cast<int64_t>(sizeof(float));
                    if (!relink) decoded.root = estimateSamplerRoot(decoded).value_or(60);
                    samples.push_back(std::move(decoded));
                }
            }
            catch (const std::exception&) { error = "Could not load the samples."; }
            juce::MessageManager::callAsync([safe, safeView, request, relink, samples = std::move(samples), error]() mutable {
                auto* destination = safe.getComponent();
                auto* mapView = safeView.getComponent();
                if (destination && !destination->projectOpenJob && mapView && mapView->isShowing() && mapView->mediaRequest == request)
                    mapView->setLoadedFiles(std::move(samples), relink, error);
            });
        }))
            current->setLoadedFiles({}, relink, "Could not load the samples.");
    };
    launchLiveSoundTool("Sampler Keyboard Map", std::move(form), samplerWindow);
    if (!files.isEmpty()) view->filesDropped(files, 0, 0);
}
}
