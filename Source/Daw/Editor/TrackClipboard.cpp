#include "Editor.h"

namespace studio::app
{
Editor::TrackClipboard Editor::captureTrackClipboard(const Arrangement& project, const std::vector<juce::Uuid>& selected)
{
    TrackClipboard captured;
    captured.content = Session::copyTracks(project, selected);
    for (auto& track : captured.content.tracks)
    {
        auto& layout = captured.layout.emplace_back();
        layout.height = timeline.targetTrackHeight(trackIndex(track.id));
        const auto capture = [&](PluginSlot& slot, size_t index) {
            if (!slot.live) return;
            slot.savedState = std::make_shared<juce::MemoryBlock>(slot.live->captureState());
            slot.live.reset();
            layout.loaded.set(index);
        };
        if (track.instrument) capture(*track.instrument, 0);
        for (size_t i = 0; i < track.plugins.size(); ++i) capture(track.plugins[i], i + 1);
    }
    return captured;
}

void Editor::storeTrackClipboard(TrackClipboard captured)
{
    trackClipboard = std::move(captured);
    ++trackClipboardRevision;
    clipboard.clear();
    midiClipboard.reset();
    rangeClipboard = {};
}

bool Editor::copyTracksToClipboard(const std::vector<juce::Uuid>& selected, bool cut)
{
    if (session.hasRecording()) return false;
    auto captured = captureTrackClipboard(session.arrangement(), selected);
    if (captured.empty()) return false;
    const auto first = trackIndex(captured.content.tracks.front().id);
    if (cut && !session.removeTracks(selected)) return false;
    storeTrackClipboard(std::move(captured));
    if (cut)
    {
        clearAudition();
        timeline.select(-1, std::min(first, static_cast<int>(session.arrangement().tracks.size()) - 1));
        midiEdited();
    }
    setStatus(cut ? "Cut selected tracks." : "Copied selected tracks.");
    return true;
}

void Editor::copyTrackSelection(bool cut) { copyTracksToClipboard(timeline.trackSelection(), cut); }

juce::String Editor::pasteTrackClipboard(const TrackClipboard& clipboardTracks, std::optional<juce::Uuid> before,
                                 bool& unloaded)
{
    auto content = clipboardTracks.content;
    const auto rate = session.sampleRate();
    for (size_t row = 0; row < content.tracks.size(); ++row)
    {
        auto& track = content.tracks[row];
        const auto& loaded = clipboardTracks.layout[row].loaded;
        const auto prepare = [&](PluginSlot& slot, size_t index, bool instrument) {
            if (!loaded.test(index)) return;
            juce::String error;
            slot.live = PluginRuntime::load(slot, rate, false, error, instrument);
            unloaded |= slot.live == nullptr;
        };
        if (track.instrument) prepare(*track.instrument, 0, true);
        for (size_t i = 0; i < track.plugins.size(); ++i) prepare(track.plugins[i], i + 1, false);
    }
    std::vector<juce::Uuid> pasted;
    if (const auto error = session.pasteTracks(std::move(content), before, pasted); error.isNotEmpty()) return error;
    std::vector<int> heights;
    for (const auto& layout : clipboardTracks.layout) heights.push_back(layout.height);
    selectInsertedTracks(pasted, heights);
    return {};
}

void Editor::pasteTrackSelection(TrackPastePosition position)
{
    const auto selected = timeline.trackSelection();
    auto row = timeline.trackCount();
    if (!selected.empty() && position != TrackPastePosition::end)
        row = position == TrackPastePosition::beforeSelection ? trackIndex(selected.front()) : trackIndex(selected.back()) + 1;
    const auto anchor = juce::isPositiveAndBelow(row, timeline.trackCount()) ? std::optional{timeline.trackId(row)} : std::nullopt;
    bool unloaded = false;
    const auto error = pasteTrackClipboard(trackClipboard, anchor, unloaded);
    setStatus(error.isNotEmpty() ? error : unloaded ? "Some VST3 inserts need to be loaded in Track Settings." : "Pasted tracks.");
}

void Editor::duplicateTrack(bool settingsOnly, std::optional<TimeRange> comp)
{
    const auto project = session.arrangement();
    const auto command = comp ? (comp->valid() ? trackCopyCompRange : trackCopyComp)
                              : (settingsOnly ? trackDuplicateSettings : trackDuplicate);
    if (!enabledCommand(command)) return;
    const auto selection = timeline.trackSelection();
    std::vector<Track> prepared;
    std::vector<int> heights;
    bool unloaded = false;
    for (int row = 0; row < static_cast<int>(project.tracks.size()); ++row)
    {
        const auto& track = project.tracks[static_cast<size_t>(row)];
        if (std::find(selection.begin(), selection.end(), track.id) == selection.end()) continue;
        auto& copy = prepared.emplace_back(track);
        heights.push_back(timeline.targetTrackHeight(row));
        unloaded |= !PluginRuntime::cloneTrackPlugins(copy, session.sampleRate());
    }
    std::vector<juce::Uuid> destinations;
    if (const auto error = session.duplicateTracks(std::move(prepared), settingsOnly, project.revision, destinations, comp); error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    selectInsertedTracks(destinations, heights);
    if (unloaded)
        setStatus("Some VST3 inserts need to be loaded in Track Settings.");
    else if (comp)
        setStatus("Copied the comp to a new muted track.");
    else if (settingsOnly)
        setStatus("Duplicated track settings.");
    else
        setStatus(destinations.size() == 1 ? "Duplicated track." : "Duplicated selected tracks.");
}

void Editor::selectInsertedTracks(const std::vector<juce::Uuid>& ids, const std::vector<int>& heights)
{
    clearAudition();
    refreshDirty();
    fitTimeline();
    for (size_t i = 0; i < ids.size(); ++i)
        if (const auto row = trackIndex(ids[i]); row >= 0) timeline.setRowHeight(row, heights[i]);
    timeline.selectTracks(ids);
    fitTimeline();
    timeline.grabKeyboardFocus();
    if (timeline.selectedTrack >= 0) scrollTrackIntoView(timeline.selectedTrack);
}

void Editor::splitStereoTrack(bool keepSource)
{
    const auto index = timeline.selectedTrack;
    if (index < 0) return;
    const auto height = timeline.trackHeight(index);
    bool unloaded = false;
    if (const auto error = session.splitStereoTrack(index, keepSource, unloaded); error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    clearAudition();
    const auto first = index + static_cast<int>(keepSource);
    timeline.select(-1, first);
    refreshDirty();
    fitTimeline();
    timeline.setRowHeight(first, height);
    timeline.setRowHeight(first + 1, height);
    fitTimeline();
    scrollTrackIntoView(first);
    setStatus(unloaded ? "Split stereo into two mono tracks. Some VST3 inserts need to be loaded in Track Settings."
                       : "Split stereo into two mono tracks.");
}

juce::String Editor::pasteLabel() const
{
    return menuCaption(clipboard.size() > 1 ? "Paste clips" : "Paste clip");
}

void Editor::paste()
{
    auto destination = std::max(0, timeline.selectedTrack);
    if (!rangeClipboard.empty())
    {
        if (timeline.hasMixedSelection() && !rangeClipboard.audio.empty() && !rangeClipboard.midi.empty())
        {
            const auto project = session.arrangement();
            for (const auto& item : audioSelection(project)) destination = std::min(destination, item.second.track);
            for (const auto& clip : midiSelection(project)) destination = std::min(destination, trackIndex(clip.track));
        }
        const auto error = session.pasteTrackRange(rangeClipboard, destination, session.position());
        if (error.isNotEmpty())
            setStatus(error);
        else
        {
            timeline.select(-1, destination);
            midiEdited();
            setStatus("Pasted the track range.");
        }
        return;
    }
    if (midiClipboard)
    {
        const auto project = session.arrangement();
        if (!juce::isPositiveAndBelow(destination, static_cast<int>(project.tracks.size())) ||
            !project.tracks[static_cast<size_t>(destination)].isMidi)
        {
            setStatus("Select an instrument track to paste a MIDI pattern.");
            return;
        }
        auto clip = *midiClipboard;
        clip.id = juce::Uuid();
        clip.clipGroup = juce::Uuid::null();
        clip.editLock = EditLock::none;
        clip.takeLane = 0;
        clip.patternLink = juce::Uuid::null();
        clip.track = project.tracks[static_cast<size_t>(destination)].id;
        clip.beat = project.timing().quarterAtTime(session.position());
        if (session.putMidiClip(clip, midiClipboard->id))
        {
            timeline.selectMidi(clip.id, destination);
            midiEdited();
        }
        else
            setStatus("The pasted pattern would exceed the timeline.");
        return;
    }
    std::vector<int> pasted;
    if (const auto error = session.pasteClips(clipboard, destination, session.position(), pasted, true); error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    timeline.selectMany(pasted, session.snapshot()[static_cast<size_t>(pasted.back())].track);
    setStatus(pasted.size() == 1 ? "Pasted clip at the playhead." : "Pasted the clip group at the playhead.");
    refreshDirty();
    fitTimeline();
    scrollTrackIntoView(timeline.selectedTrack);
}

void Editor::stepHistory(bool redoEdit)
{
    effectsRack.flushDeviceEditors();
    applyHistoryChange([&] { return redoEdit ? session.redo() : session.undo(); });
}

void Editor::applyHistoryChange(const std::function<bool()>& change)
{
    const auto before = session.arrangement();
    auto midiSelection = timeline.midiSelection();
    std::optional<juce::Uuid> selectedId;
    if (juce::isPositiveAndBelow(timeline.selectedTrack, static_cast<int>(before.tracks.size())))
        selectedId = before.tracks[static_cast<size_t>(timeline.selectedTrack)].id;
    if (!change())
        return;
    clearAudition();
    const auto project = session.arrangement();
    if (project.folderHistory && project.folderHistory != before.folderHistory)
        applyTrackFolders(*project.folderHistory);
    if (!midiSelection.empty())
    {
        std::map<juce::Uuid, juce::Uuid> clipTracks;
        for (const auto& clip : project.midiClips) clipTracks.emplace(clip.id, clip.track);
        std::erase_if(midiSelection, [&](const juce::Uuid& id) { return !clipTracks.contains(id); });
        if (!midiSelection.empty()) selectedId = clipTracks.at(midiSelection.back());
    }
    const auto current = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const Track& track) { return selectedId == track.id; });
    const auto index = current == project.tracks.end() ? -1 : static_cast<int>(current - project.tracks.begin());
    timeline.selectMidiMany(std::move(midiSelection), index);
    refreshDirty();
    fitTimeline();
}
}
