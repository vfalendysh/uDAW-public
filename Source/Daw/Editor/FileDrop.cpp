#include "Editor.h"
#include "../../Shared/UserWorkspace.h"
#include "../AudioFileFormats.h"
#include "../AudioPreviewPane.h"
#include "../BatchSampleView.h"

namespace studio::app
{
bool Editor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& path : files)
        if (const juce::File file(path); AudioFileFormats::canImport(file) || file.hasFileExtension("mid;midi"))
            return true;
    return false;
}

void Editor::filesDropped(const juce::StringArray& files, int x, int y)
{
    if (!guitarTabLanes.empty() && viewport.getLocalBounds().contains(viewport.getLocalPoint(this, juce::Point<int>{x, y})))
    {
        const auto point = timeline.getLocalPoint(this, juce::Point<int>{x, y});
        const auto row = timeline.trackAt(point.y);
        if (timeline.guitarTabBounds(row).contains(point) || timeline.musicScoreBounds(row).contains(point)) return;
    }
    // Dragging a slicer pattern back to its instrument should keep the
    // existing voice. Ordinary MIDI files still use the multi-track importer.
    if (files.size() == 1 && juce::File(files[0]).hasFileExtension("mid") &&
        juce::File(files[0]).getFileName().startsWith("uDAW Vocal Slicer ") &&
        viewport.getLocalBounds().contains(viewport.getLocalPoint(this, juce::Point<int>{x, y})))
    {
        const auto point = timeline.getLocalPoint(this, juce::Point<int>{x, y});
        const auto row = timeline.trackAt(point.y);
        const auto project = session.arrangement();
        if (juce::isPositiveAndBelow(row, static_cast<int>(project.tracks.size())))
        {
            const auto& target = project.tracks[static_cast<size_t>(row)];
            if (target.isMidi)
            {
                juce::Uuid clip;
                MidiPattern pattern;
                const auto at = timeline.snapTime(timeline.timeAt(point.x));
                if (target.frozen || target.editLock != EditLock::none || projectOpenJob || session.hasRecording() ||
                    Session::readMidiLoop(juce::File(files[0]), pattern).isNotEmpty() ||
                    !session.placeLoopPattern(tr("Vocal Slicer"), std::move(pattern), at, target.id, false, project.revision, clip))
                    return setStatus("Choose an editable MIDI track for these samples.");
                timeline.selectMidi(clip, row);
                midiEdited();
                return;
            }
        }
    }
    const auto allAudio = !files.isEmpty() && std::all_of(files.begin(), files.end(),
        [](const auto& path) { return AudioFileFormats::canImport(juce::File(path)); });
    if (allAudio && viewport.getLocalBounds().contains(viewport.getLocalPoint(this, juce::Point<int>{x, y})))
    {
        const auto row = timeline.trackAt(timeline.getLocalPoint(this, juce::Point<int>{x, y}).y);
        const auto project = session.arrangement();
        if (juce::isPositiveAndBelow(row, static_cast<int>(project.tracks.size())) && project.tracks[static_cast<size_t>(row)].isMidi)
        {
            const auto& target = project.tracks[static_cast<size_t>(row)];
            if (target.frozen || target.editLock != EditLock::none || projectOpenJob || session.hasRecording())
            {
                setStatus("Choose an editable MIDI track for these samples.");
                return;
            }
            if (target.sampleInstrument && target.sampleInstrument->padBank)
            {
                selectTrack(row);
                showSamplerPads(files.size() == 1 ? juce::File(files[0]) : juce::File{});
                if (files.size() != 1) setStatus("Drop one audio file onto each destination pad.");
                return;
            }
            const auto mapped = target.sampleInstrument && target.sampleInstrument->keyboard;
            if (files.size() == 1 && !mapped)
                loadSamplerForTrack(target.id, juce::File(files[0]), project.revision);
            else
            {
                selectTrack(row);
                showSamplerKeyboardMap(target, target.sampleInstrument, files);
            }
            return;
        }
    }
    for (const auto& path : files)
    {
        const juce::File file(path);
        if (file.hasFileExtension("mid;midi")) importMidiFile(file);
        else if (AudioFileFormats::canImport(file)) importFile(file);
    }
}

std::optional<double> Editor::attachmentPoint(const Arrangement& project, int selected, int command)
{
    if (!juce::isPositiveAndBelow(selected, static_cast<int>(project.clips.size())))
        return {};
    const auto& clip = project.clips[static_cast<size_t>(selected)];
    if (command == editAttachStart)
    {
        if (clip.start > 0.0 && !attachmentPoint(project, selected, editAttachClip) &&
            !attachmentPoint(project, selected, editAttachTrack))
            return 0.0;
        return {};
    }
    const auto previousTrack = command == editAttachTrack;
    const auto targetTrack = clip.track - (previousTrack ? 1 : 0);
    const Clip* target = nullptr;
    for (size_t i = 0; i < project.clips.size(); ++i)
    {
        const auto& candidate = project.clips[i];
        if (candidate.track != targetTrack || &candidate == &clip)
            continue;
        if (previousTrack ? target == nullptr || candidate.end() > target->end()
                          : (candidate.start < clip.start || (candidate.start == clip.start && static_cast<int>(i) < selected)) &&
                            (target == nullptr || candidate.start >= target->start))
            target = &candidate;
    }
    if (target == nullptr || target->end() + (clip.out - clip.in) > Session::maxTime)
        return {};
    return target->end();
}

void Editor::attachClip(int command)
{
    const auto project = session.arrangement();
    const auto target = attachmentPoint(project, timeline.selected, command);
    if (!target || session.hasRecording())
        return;
    auto clip = project.clips[static_cast<size_t>(timeline.selected)];
    clip.start = *target;
    session.edit(timeline.selected, clip);
    fitTimeline();
    refreshDirty();
}

void Editor::choosePath(const juce::String& title, const juce::File& initial, const juce::String& filter,
                int mode, FileAction action, bool audioPreview, std::function<void(Editor&)> cancelled)
{
    if (chooser != nullptr || confirming || session.hasRecording())
        return;
    const auto safe = juce::Component::SafePointer<Editor>(this);
    if (audioPreview)
    {
        filePreview = std::make_unique<AudioPreviewPane>(previewWorker, session.sampleRate());
        filePreview->audition = [safe](std::shared_ptr<const AudioSource> source) {
            if (auto* editor = safe.getComponent(); editor && (!source || editor->devices.getCurrentAudioDevice() != nullptr))
                return editor->session.previewAudio(std::move(source));
            return false;
        };
        filePreview->isPlaying = [safe] {
            if (auto* editor = safe.getComponent()) return editor->session.isPreviewingAudio();
            return false;
        };
    }
    chooser = std::make_unique<juce::FileChooser>(tr(title), initial, filter, !audioPreview, false, this);
    chooser->launchAsync(mode,
        [safe, action = std::move(action), cancelled = std::move(cancelled)](const juce::FileChooser& dialog)
        {
            const auto file = dialog.getResult();
            if (auto* editor = safe.getComponent())
            {
                editor->chooser.reset();
                editor->filePreview.reset();
                if (file != juce::File{})
                    action(*editor, file);
                else if (cancelled)
                    cancelled(*editor);
            }
        }, filePreview.get());
}

void Editor::chooseImportAudio()
{
    using Browser = juce::FileBrowserComponent;
    choosePath("Import Audio", userWorkspace::folder(userWorkspace::samples), AudioFileFormats::fileFilter(), Browser::openMode | Browser::canSelectFiles,
        [](Editor& editor, const juce::File& file) { editor.importFile(file); }, true);
}

void Editor::chooseClipReplacement()
{
    const auto index = timeline.selected;
    const auto clips = session.snapshot();
    if (!juce::isPositiveAndBelow(index, static_cast<int>(clips.size())))
        return;
    const auto path = timeline.audioPath(clips[static_cast<size_t>(index)]);
    const auto initial = path.isEmpty() ? juce::File{} : juce::File(path).getParentDirectory();
    using Browser = juce::FileBrowserComponent;
    choosePath("Replace Clip Audio", initial, AudioFileFormats::fileFilter(), Browser::openMode | Browser::canSelectFiles,
        [index, revision = session.revision()](Editor& editor, const juce::File& file) {
            if (editor.session.revision() != revision)
            {
                editor.setStatus("The project changed before the clip could be replaced.");
                return;
            }
            const auto error = editor.session.replaceClipAudio(file, index);
            if (error.isNotEmpty())
            {
                editor.setStatus(error);
                return;
            }
            editor.refreshDirty();
            editor.fitTimeline();
            editor.setStatus(trf("Replaced clip audio with {0}.", {file.getFileName()}));
        }, true);
}

void Editor::chooseBatchSample()
{
    const auto project = session.arrangement();
    const auto index = timeline.selected;
    if (!juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size())))
        return;
    const auto path = timeline.audioPath(project.clips[static_cast<size_t>(index)]);
    const auto initial = path.isEmpty() ? userWorkspace::folder(userWorkspace::samples) : juce::File(path).getParentDirectory();
    using Browser = juce::FileBrowserComponent;
    choosePath("Choose sample for matching clips", initial, AudioFileFormats::fileFilter(), Browser::openMode | Browser::canSelectFiles,
        [index, revision = project.revision, selection = timeline.selection()](Editor& editor, const juce::File& file) {
            const auto snapshot = editor.session.arrangement();
            if (snapshot.revision == revision && !editor.takeFinishThread.joinable() && !editor.session.hasRecording())
                editor.showBatchSample(file, snapshot, index, selection);
            else
                editor.setStatus("The project changed. Reopen the sample batch to preview the matches.");
        }, true);
}

juce::Component::SafePointer<juce::DialogWindow> Editor::showBatchSample(const juce::File& file, const Arrangement& project,
                                                                        int anchor, const std::vector<int>& selection)
{
    auto form = std::make_unique<BatchSampleView>(file, project, anchor, selection, session.sampleRate());
    form->submit = [safe = juce::Component::SafePointer<Editor>(this), file, revision = project.revision]
        (const std::vector<int>& matches, Session::BatchSampleAction action) -> juce::String {
        auto* editor = safe.getComponent();
        if (editor == nullptr || editor->takeFinishThread.joinable() || editor->projectOpenJob)
            return "Wait for the current project operation to finish.";
        const auto error = editor->session.applyBatchSample(file, matches, action, revision);
        if (error.isNotEmpty()) return error;
        editor->midiEdited();
        const auto message = action == Session::BatchSampleAction::newLayer
            ? "Created a sample layer with {0} clips." : "Replaced the audio in {0} clips.";
        editor->setStatus(trf(message, {juce::String(static_cast<int>(matches.size()))}));
        return {};
    };
    return launchSettingsDialog(std::move(form), *this, tr("Layer or replace sample"));
}

void Editor::chooseAudioToAppend()
{
    const auto project = session.arrangement();
    const auto track = timeline.selectedTrack;
    if (!juce::isPositiveAndBelow(track, static_cast<int>(project.tracks.size())))
        return;
    using Browser = juce::FileBrowserComponent;
    choosePath(trf("Append Audio to {0}", {project.tracks[static_cast<size_t>(track)].name}), {}, AudioFileFormats::fileFilter(),
               Browser::openMode | Browser::canSelectFiles,
        [id = project.tracks[static_cast<size_t>(track)].id](Editor& editor, const juce::File& file) {
            const auto tracks = editor.session.arrangement().tracks;
            const auto found = std::find_if(tracks.begin(), tracks.end(), [&](const Track& row) { return row.id == id; });
            if (found == tracks.end())
            {
                editor.setStatus("The destination track is unavailable.");
                return;
            }
            const auto index = static_cast<int>(found - tracks.begin());
            const auto error = editor.session.appendAudio(file, index);
            if (error.isNotEmpty())
            {
                editor.setStatus(error);
                return;
            }
            editor.timeline.select(static_cast<int>(editor.session.snapshot().size()) - 1, index);
            editor.refreshDirty();
            editor.fitTimeline();
            editor.scrollTrackIntoView(index);
            editor.setStatus(trf("Appended {0} to {1}.", {file.getFileName(), found->name}));
        }, true);
}

void Editor::importFile(const juce::File& file)
{
    const auto error = session.importAudio(file, session.position());
    if (error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    refreshDirty();
    const auto clips = session.snapshot();
    const auto track = clips.back().track;
    timeline.select(static_cast<int>(clips.size()) - 1, track);
    fitTimeline();
    scrollTrackIntoView(track);
    setStatus(trf("Imported {0} at the playhead.", {file.getFileName()}));
}
}
