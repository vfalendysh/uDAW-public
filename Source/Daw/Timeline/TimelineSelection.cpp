#include "Timeline.h"
#include "../ClipGrouping.h"
#include <algorithm>
#include <unordered_map>
#include <utility>

namespace studio::app
{
void Timeline::select(int index, int track)
{
    selectMany(index < 0 ? std::vector<int>{} : std::vector<int>{index}, track);
}

void Timeline::selectMany(const std::vector<int>& indices, int track)
{
    selectClipSets(indices, {}, track);
}

void Timeline::selectMidi(const juce::Uuid& id, int track)
{
    selectMidiMany({id}, track);
}

void Timeline::selectMidiMany(std::vector<juce::Uuid> ids, int track)
{
    selectClipSets({}, std::move(ids), track);
}

void Timeline::selectClipSets(const std::vector<int>& indices, std::vector<juce::Uuid> ids, int track)
{
    clearEditRange();
    selectedTrackRows.clear();
    trackSelectionAnchor.reset();
    selectedClips.clear();
    selectedClips.insert(indices.begin(), indices.end());
    selected = indices.empty() ? -1 : indices.back();
    selectedTrack = track;
    setMidiSelection(std::move(ids));
    repaint();
    if (onSelectionChange) onSelectionChange();
}

std::vector<int> Timeline::selection() const { return {selectedClips.begin(), selectedClips.end()}; }

const std::vector<juce::Uuid>& Timeline::midiSelection() const { return selectedMidiClips; }

void Timeline::setMidiSelection(std::vector<juce::Uuid> ids)
{
    // Preserve selection order for focus and persistence, index membership for painting and commands.
    selectedMidiClips = std::move(ids);
    selectedMidiIds.clear();
    selectedMidiIds.reserve(selectedMidiClips.size());
    selectedMidiIds.insert(selectedMidiClips.begin(), selectedMidiClips.end());
    selectedMidi = selectedMidiClips.empty() ? std::nullopt : std::optional{selectedMidiClips.back()};
}

bool Timeline::isMidiClipSelected(const juce::Uuid& id) const { return selectedMidiIds.contains(id); }

bool Timeline::hasMixedSelection() const { return !selectedClips.empty() && !selectedMidiClips.empty(); }

void Timeline::selectTrackClips()
{
    const auto row = selectedTrack;
    if (row < 0 || row >= trackCount() || trackHidden(row)) return;
    const auto project = session.arrangement();
    std::vector<int> audio;
    std::vector<juce::Uuid> midi;
    for (int i = 0; i < static_cast<int>(project.clips.size()); ++i)
    {
        const auto& clip = project.clips[static_cast<size_t>(i)];
        if (clip.track == row && !clipBounds(clip).isEmpty()) audio.push_back(i);
    }
    const auto timing = project.timing();
    for (const auto& clip : project.midiClips)
        if (clip.track == trackId(row) && !midiBounds(clip, row, timing).isEmpty()) midi.push_back(clip.id);
    selectClipSets(audio, std::move(midi), row);
}

bool Timeline::canSelectAllClips() const { return collectVisibleClips(nullptr); }

bool Timeline::collectVisibleClips(VisibleClips* result) const
{
    const auto project = session.arrangement();
    if (project.clips.empty() && project.midiClips.empty()) return false;

    // A menu query stops at the first match. For selection, preserve track order
    // without scanning the entire project once per track.
    const auto count = trackCount();
    std::vector<VisibleClips> rows(result ? static_cast<size_t>(count) : 0);
    for (int i = 0; i < static_cast<int>(project.clips.size()); ++i)
    {
        const auto& clip = project.clips[static_cast<size_t>(i)];
        if (!juce::isPositiveAndBelow(clip.track, count) || trackHidden(clip.track) || clipBounds(clip).isEmpty()) continue;
        if (!result) return true;
        rows[static_cast<size_t>(clip.track)].audio.push_back(i);
    }
    if (!project.midiClips.empty())
    {
        std::unordered_map<juce::Uuid, size_t> visibleRows;
        for (int row = 0; row < count; ++row)
            if (!trackHidden(row)) visibleRows.emplace(trackId(row), static_cast<size_t>(row));
        const auto timing = project.timing();
        for (const auto& clip : project.midiClips)
        {
            const auto row = visibleRows.find(clip.track);
            if (row == visibleRows.end() || midiBounds(clip, static_cast<int>(row->second), timing).isEmpty()) continue;
            if (!result) return true;
            rows[row->second].midi.push_back(clip.id);
        }
    }
    if (!result) return false;
    for (const auto& row : rows)
    {
        result->audio.insert(result->audio.end(), row.audio.begin(), row.audio.end());
        result->midi.insert(result->midi.end(), row.midi.begin(), row.midi.end());
    }
    return !result->audio.empty() || !result->midi.empty();
}

void Timeline::selectAllClips()
{
    VisibleClips clips;
    // An empty clip selection routes Delete to track removal. Keep the previous context intact.
    if (!collectVisibleClips(&clips)) return;
    auto focus = selectedTrack;
    if (!juce::isPositiveAndBelow(focus, trackCount()) || trackHidden(focus))
    {
        focus = 0;
        while (focus < trackCount() && trackHidden(focus)) ++focus;
    }
    selectClipSets(clips.audio, std::move(clips.midi), focus);
}

bool Timeline::hasEditRange() const { return editRange.valid() && !rangeTracks.empty(); }

void Timeline::clearEditRange()
{
    if (!editRange.valid() && rangeTracks.empty()) return;
    editRange = {};
    rangeMovePreview.reset();
    rangeTracks.clear();
    repaint();
}

bool Timeline::hasMultipleTracksSelected() const { return selectedTrackRows.size() > 1; }

bool Timeline::isTrackSelected(int index) const
{
    if (!juce::isPositiveAndBelow(index, trackCount())) return false;
    return selectedTrackRows.empty() ? index == selectedTrack : selectedTrackRows.contains(rowIds[static_cast<size_t>(index)]);
}

bool Timeline::isMidiTrack(int index) const
{
    return juce::isPositiveAndBelow(index, trackCount()) && midiTracks[static_cast<size_t>(index)];
}

std::vector<juce::Uuid> Timeline::trackSelection() const
{
    std::vector<juce::Uuid> result;
    for (int index = 0; index < trackCount(); ++index)
        if (isTrackSelected(index)) result.push_back(rowIds[static_cast<size_t>(index)]);
    return result;
}

void Timeline::selectTracks(const std::vector<juce::Uuid>& ids)
{
    clearEditRange();
    selectedClips.clear();
    setMidiSelection({});
    selected = -1;
    selectedTrackRows.clear();
    selectedTrackRows.insert(ids.begin(), ids.end());
    const auto first = std::find_if(rowIds.begin(), rowIds.end(), [&](const auto& id) { return selectedTrackRows.contains(id); });
    trackSelectionAnchor = first == rowIds.end() ? std::nullopt : std::optional{*first};
    selectedTrack = first == rowIds.end() ? -1 : static_cast<int>(first - rowIds.begin());
    repaint();
    if (onSelectionChange) onSelectionChange();
}

void Timeline::extendTrackSelection(int index, bool range)
{
    clearEditRange();
    if (!juce::isPositiveAndBelow(index, trackCount())) return;
    const auto id = rowIds[static_cast<size_t>(index)];
    const auto focus = juce::isPositiveAndBelow(selectedTrack, trackCount())
        ? rowIds[static_cast<size_t>(selectedTrack)] : id;
    if (range)
    {
        const auto anchor = std::find(rowIds.begin(), rowIds.end(), trackSelectionAnchor.value_or(focus));
        const auto anchorRow = anchor == rowIds.end() || trackHidden(static_cast<int>(anchor - rowIds.begin()))
            ? index : static_cast<int>(anchor - rowIds.begin());
        trackSelectionAnchor = rowIds[static_cast<size_t>(anchorRow)];
        const auto [first, last] = std::minmax({trackTop(index), trackTop(anchorRow)});
        selectedTrackRows.clear();
        for (int row : displayedRows)
            if (trackTop(row) >= first && trackTop(row) <= last) selectedTrackRows.insert(trackId(row));
    }
    else
    {
        if (selectedTrackRows.empty() && selectedTrack >= 0) selectedTrackRows.insert(focus);
        if (selectedTrackRows.erase(id) == 0) selectedTrackRows.insert(id);
        if (!selectedTrackRows.contains(id))
            index = static_cast<int>(std::find_if(rowIds.begin(), rowIds.end(), [&](const juce::Uuid& row) {
                return selectedTrackRows.contains(row);
            }) - rowIds.begin());
        trackSelectionAnchor = index < trackCount() ? std::optional{rowIds[static_cast<size_t>(index)]} : std::nullopt;
    }
    selectedClips.clear();
    setMidiSelection({});
    selected = -1;
    selectedTrack = index < trackCount() ? index : -1;
    repaint();
    if (onSelectionChange) onSelectionChange();
}

void Timeline::toggleClipAt(const Arrangement& project, juce::Point<int> point)
{
    const auto row = trackAt(point.y);
    auto audio = selection();
    auto midi = selectedMidiClips;
    if (isMidiRow(row))
    {
        if (const auto* clip = midiAt(project, row, point))
        {
            const auto removing = std::find(midi.begin(), midi.end(), clip->id) != midi.end();
            for (const auto& id : suspendClipGroups ? std::vector{clip->id} : groupedMidiClips(project.midiClips, *clip))
            {
                std::erase(midi, id);
                if (!removing) midi.push_back(id);
            }
            selectClipSets(audio, std::move(midi), row);
        }
    }
    else if (const auto hit = clipAt(project.clips, point); hit >= 0)
    {
        const auto removing = selectedClips.contains(hit);
        for (const auto index : suspendClipGroups ? std::vector{hit} : groupedAudioClips(project.clips, hit))
        {
            std::erase(audio, index);
            if (!removing) audio.push_back(index);
        }
        selectClipSets(audio, std::move(midi), row);
    }
}

void Timeline::selectBox(const Arrangement& project, juce::Rectangle<int> box, bool add)
{
    auto audio = add ? selection() : std::vector<int>{};
    auto midi = add ? selectedMidiClips : std::vector<juce::Uuid>{};
    const auto insert = [](auto& list, const auto& value) {
        if (std::find(list.begin(), list.end(), value) == list.end()) list.push_back(value);
    };
    auto first = trackCount();
    for (int i = 0; i < static_cast<int>(project.clips.size()); ++i)
    {
        const auto& clip = project.clips[static_cast<size_t>(i)];
        if (trackHidden(clip.track) || !clipBounds(clip).intersects(box)) continue;
        first = std::min(first, clip.track);
        for (const auto index : suspendClipGroups ? std::vector{i} : groupedAudioClips(project.clips, i)) insert(audio, index);
    }
    const auto timing = project.timing();
    for (const auto& clip : project.midiClips)
    {
        const auto row = static_cast<int>(std::find(rowIds.begin(), rowIds.end(), clip.track) - rowIds.begin());
        if (row >= trackCount() || trackHidden(row) || !midiBounds(clip, row, timing).intersects(box)) continue;
        first = std::min(first, row);
        for (const auto& id : suspendClipGroups ? std::vector{clip.id} : groupedMidiClips(project.midiClips, clip)) insert(midi, id);
    }
    selectClipSets(audio, std::move(midi), first < trackCount() ? first : selectedTrack);
}
}
