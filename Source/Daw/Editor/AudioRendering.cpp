#include "Editor.h"

namespace studio::app
{
void Editor::previewReverse()
{
    if (session.isPreviewingAudio())
    {
        stopSoundPreview();
        return;
    }
    const auto project = session.arrangement();
    const auto selection = audioSelection(project);
    if (selection.size() != 1)
        return;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    const auto request = ++soundPreviewRequest;
    stretchBusy = true;
    if (!juce::Thread::launch([safe, clip = selection.front().second, rate = session.sampleRate(),
                               budget = session.audioMemoryAvailable(), revision = project.revision, request] {
        auto preview = Session::renderReversePreview(clip, rate, budget);
        juce::MessageManager::callAsync([safe, preview = std::move(preview), revision, request] {
            auto* editor = safe.getComponent();
            if (!editor) return;
            editor->stretchBusy = false;
            if (editor->soundPreviewRequest != request || editor->session.revision() != revision) return;
            if (preview && editor->session.previewAudio(preview)) editor->setStatus("Previewing reversed audio.");
            else editor->setStatus("Could not preview reversed audio.");
        });
    }))
    {
        stretchBusy = false;
        setStatus("Could not preview reversed audio.");
    }
}

void Editor::combineAudioClips(Session::ClipSequence sequence)
{
    const auto [progress, complete, changed] = [sequence] {
        switch (sequence)
        {
            case Session::ClipSequence::endToEnd:
                return std::array{"Joining clips...", "Joined the selected clips.", "The project changed before the joined clip could be applied."};
            case Session::ClipSequence::compound:
                return std::array{"Packing compound clip...", "Packed the selected clips.", "The project changed before the compound clip could be applied."};
            default:
                return std::array{"Consolidating clips...", "Consolidated the selected clips.", "The project changed before the consolidated clip could be applied."};
        }
    }();
    const auto project = session.arrangement();
    const auto selection = audioSelection(project);
    std::vector<Clip> clips;
    std::vector<int> indices;
    for (const auto& [index, clip] : selection)
    {
        indices.push_back(index);
        clips.push_back(clip);
    }
    std::sort(indices.begin(), indices.end());
    const auto safe = juce::Component::SafePointer<Editor>(this);
    stretchBusy = true;
    setStatus(progress);
    if (!juce::Thread::launch([safe, clips = std::move(clips), indices = std::move(indices), revision = project.revision, sequence, complete, changed,
                               rate = session.sampleRate(), budget = session.audioMemoryAvailable(), bpm = project.bpm,
                               meter = project.signature, map = project.tempoChanges]() mutable {
        Clip merged;
        const auto error = Session::renderConsolidation(std::move(clips), rate, budget, merged, sequence, {bpm, meter, map});
        juce::MessageManager::callAsync([safe, indices = std::move(indices), revision, merged = std::move(merged), error, complete, changed]() mutable {
            auto* editor = safe.getComponent();
            if (!editor) return;
            editor->stretchBusy = false;
            if (error.isNotEmpty()) { editor->setStatus(error); return; }
            int index = -1;
            const auto track = merged.track;
            if (!editor->session.installConsolidation(indices, std::move(merged), revision, index))
            {
                editor->setStatus(changed);
                return;
            }
            editor->timeline.select(index, track);
            editor->midiEdited();
            editor->setStatus(complete);
        });
    }))
    {
        stretchBusy = false;
        setStatus("Could not start the audio edit.");
    }
}

void Editor::unpackCompoundClip()
{
    if (!enabledCommand(editUnpackCompound)) return;
    const auto project = session.arrangement();
    const auto index = timeline.selected;
    const auto track = project.clips[static_cast<size_t>(index)].track;
    std::vector<int> events;
    if (const auto error = session.unpackCompoundClip(index, project.revision, events); error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    timeline.selectMany(events, track);
    midiEdited();
    setStatus("Unpacked the source clips.");
}

void Editor::startAudioStretch(int index, Clip clip, double duration, uint64_t revision)
{
    startClipRender({{index, std::move(clip)}}, revision, "Stretching audio...",
        [duration](Clip& item, int64_t budget) { return Session::renderStretchedClip(item, duration, budget); });
}

void Editor::renderAudioEdit(const char* status, AudioEdit render)
{
    const auto project = session.arrangement();
    startClipRender(audioSelection(project), project.revision, status, std::move(render));
}

std::vector<std::pair<int, Clip>> Editor::audioSelection(const Arrangement& project) const
{
    std::vector<std::pair<int, Clip>> clips;
    for (const auto index : timeline.selection())
        if (juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size())))
            clips.emplace_back(index, project.clips[static_cast<size_t>(index)]);
    return clips;
}

void Editor::startClipRender(std::vector<std::pair<int, Clip>> edits, uint64_t revision, const char* status, AudioEdit render)
{
    startAudioEditBatch(std::move(edits), revision, status, [render = std::move(render)](auto& batch, int64_t budget) {
        for (auto& [index, clip] : batch)
        {
            juce::ignoreUnused(index);
            const auto original = clip.source;
            if (const auto error = render(clip, budget); error.isNotEmpty()) return error;
            if (clip.source != original)
                budget -= static_cast<int64_t>(clip.source->samples.getNumSamples()) *
                          clip.source->samples.getNumChannels() * static_cast<int64_t>(sizeof(float));
        }
        return juce::String{};
    });
}

void Editor::startAudioEditBatch(std::vector<std::pair<int, Clip>> edits, uint64_t revision, const char* status, AudioBatchEdit render)
{
    if (edits.empty() || stretchBusy || session.hasRecording() || session.revision() != revision)
        return;
    const auto remaining = session.audioMemoryAvailable();
    const auto safe = juce::Component::SafePointer<Editor>(this);
    stretchBusy = true;
    setStatus(status);
    if (!juce::Thread::launch([safe, edits = std::move(edits), revision, remaining, render = std::move(render)]() mutable {
        juce::String error;
        try
        {
            error = render(edits, remaining);
        }
        catch (const std::bad_alloc&) { error = "Could not allocate audio for this edit."; }
        juce::MessageManager::callAsync([safe, edits = std::move(edits), revision, error]() mutable {
            auto* editor = safe.getComponent();
            if (!editor)
                return;
            editor->stretchBusy = false;
            if (error.isNotEmpty())
                editor->setStatus(error);
            else if (!editor->session.installRenderedClips(std::move(edits), revision))
                editor->setStatus("The project changed before the audio edit could be applied.");
            else if (editor->session.revision() == revision)
                editor->setStatus("The selected clips already match these settings.");
            else
            {
                editor->midiEdited();
                editor->setStatus(trf("Audio edit applied. Use {0} to revert.", {editor->shortcutTooltip("Undo", editUndo)}));
            }
        });
    }))
    {
        stretchBusy = false;
        setStatus("Could not start the audio edit.");
    }
}
}
