#include "Timeline.h"
#include "../Application/AppHelpers.h"
#include "../AutoScoreLane.h"
#include "../PianoRoll.h"
#include "../TimelineControls.h"
#include "../TrackFolderButton.h"
#include <algorithm>
#include <iterator>
#include <utility>

namespace studio::app
{
Timeline::Timeline(Session& model)
    : expandedHeight(defaultExpandedTrackHeight), session(model), midiEditorHeight(PianoRoll::height)
{
    setWantsKeyboardFocus(true);
}

void Timeline::fit(int width, int height, double masterDuration)
{
    const auto project = session.arrangement();
    const auto timing = project.timing();
    auto end = std::max(session.position(), masterDuration);
    for (const auto& clip : project.clips)
        end = std::max(end, clip.end());
    for (const auto& clip : project.midiClips)
        end = std::max(end, timing.timeAtQuarter(clip.end()));
    for (const auto& marker : project.markers)
        end = std::max(end, marker.end.value_or(marker.time));
    if (!project.chords.empty())
        end = std::max(end, timing.timeAtQuarter(project.chords.back().beat));
    if (!timing.changes.empty())
        end = std::max(end, timing.timeAtBar(timing.changes.back().bar));
    for (const auto& track : project.tracks)
    {
        if (track.autoScore && track.autoScoreVisible) end = std::max(end, track.autoScore->back().end);
        for (const auto& envelope : track.automation)
            if (!envelope.empty()) end = std::max(end, envelope.back().time);
    }
    end = std::max(end, project.range.end);
    syncRows(project);
    setSize(juce::jmax(width, xAt(end + 5)), juce::jmax(height, rowsHeight + (project.tracks.empty() ? 0 : newTrackDropHeight)));
    repaint();
}

bool Timeline::trackHidden(int track) const
{
    if (!juce::isPositiveAndBelow(track, trackCount())) return false;
    const auto* folder = folderAt(track);
    return trackHiddenIndividually(track) || (folder && folder->collapsed);
}

bool Timeline::trackHiddenIndividually(int track) const { return hiddenTrackIds.contains(trackId(track)); }

const TrackFolder* Timeline::folderAt(int track) const
{
    if (!juce::isPositiveAndBelow(track, static_cast<int>(folderRows.size()))) return nullptr;
    const auto folder = folderRows[static_cast<size_t>(track)];
    return folder < 0 ? nullptr : &trackFolders[static_cast<size_t>(folder)];
}

const std::vector<Timeline::FolderPlacement>& Timeline::folderLayout() const { return folderPlacements; }

const std::vector<TrackFolder>& Timeline::folders() const { return trackFolders; }

bool Timeline::canCreateFolder() const { return trackFolders.size() < TrackFolder::maximumCount; }

void Timeline::updateFolders(std::vector<TrackFolder> folders)
{
    trackFolders = std::move(folders);
    clearEditRange();
    resizeRows();
}

bool Timeline::hasHiddenTracks() const
{
    return std::any_of(rowIds.begin(), rowIds.end(), [&](const auto& id) { return hiddenTrackIds.contains(id); });
}

void Timeline::hideTracks(const std::vector<juce::Uuid>& tracks)
{
    hiddenTrackIds.insert(tracks.begin(), tracks.end());
    resizeRows();
}

void Timeline::showTrack(const juce::Uuid& id)
{
    if (hiddenTrackIds.erase(id) != 0) resizeRows();
}

void Timeline::showAllTracks()
{
    hiddenTrackIds.clear();
    resizeRows();
}

void Timeline::syncRows(const Arrangement& project)
{
    tempo.update(project.timing());
    masterAutomation.id = juce::Uuid::null();
    masterAutomation.mix = project.master.mix;
    masterAutomation.colourPreset = project.master.colourPreset;
    masterAutomation.colourIndex = project.master.colourIndex;
    masterAutomation.automationVisibility = project.master.automationVisibility;
    masterAutomation.hiddenAutomationLanes = project.master.hiddenAutomationLanes;
    for (size_t lane = 0; lane < shownMasterLanes.size(); ++lane)
    {
        masterAutomation.automation[lane] = project.master.automation[lane];
        masterAutomation.automationLanes[lane] = project.master.automationLanes[lane];
    }
    const auto& tracks = project.tracks;
    const auto selectedRow = !selectedTrackRows.empty() && juce::isPositiveAndBelow(selectedTrack, trackCount())
        ? std::optional{rowIds[static_cast<size_t>(selectedTrack)]} : std::nullopt;
    rowIds.clear();
    rowIds.reserve(tracks.size());
    takeRows.clear();
    frozenTracks.clear();
    midiTracks.clear();
    automationLayouts.clear();
    pluginLaneLayouts.clear();
    visibleScores.clear();
    automationMasks.clear();
    existingAutomationMasks.clear();
    for (const auto& track : tracks)
    {
        rowIds.push_back(track.id);
        frozenTracks.push_back(track.frozen);
        midiTracks.push_back(track.isMidi);
        automationLayouts.push_back(track.automationLanes);
        auto& pluginLanes = pluginLaneLayouts.emplace_back();
        for (int insert = -1; insert < static_cast<int>(track.plugins.size()); ++insert)
            if (const auto* slot = pluginAutomationSlot(track, insert))
                for (const auto& lane : slot->timelineLanes)
                    if (lane.visible) pluginLanes.push_back({insert, lane.id, lane.compact, slot->id});
        visibleScores.push_back(track.autoScore && track.autoScoreVisible);
        const auto legacy = legacyAutomationRows.find(track.id);
        const auto legacyVisibility = legacy == legacyAutomationRows.end() ? 0 : legacy->second;
        automationMasks.push_back(track.automationVisibility.value_or(legacyVisibility));
        existingAutomationMasks.push_back(track.existingAutomationLanes(legacyVisibility));
    }
    if (selectedRow)
    {
        std::erase_if(selectedTrackRows, [&](const auto& id) { return std::find(rowIds.begin(), rowIds.end(), id) == rowIds.end(); });
        auto row = std::find(rowIds.begin(), rowIds.end(), *selectedRow);
        if (row == rowIds.end())
            row = std::find_if(rowIds.begin(), rowIds.end(), [&](const juce::Uuid& id) { return selectedTrackRows.contains(id); });
        selectedTrack = row == rowIds.end() ? -1 : static_cast<int>(row - rowIds.begin());
    }
    for (const auto& clip : project.clips)
        if (clip.lane > 0 && !frozenTracks[static_cast<size_t>(clip.track)])
            takeRows[clip.track].insert(clip.lane);
    for (const auto& clip : project.midiClips)
        if (clip.takeLane > 0)
            if (const auto row = std::find(rowIds.begin(), rowIds.end(), clip.track); row != rowIds.end())
                takeRows[static_cast<int>(row - rowIds.begin())].insert(clip.takeLane);
    std::erase_if(selectedClips, [&](int i) { return !juce::isPositiveAndBelow(i, static_cast<int>(project.clips.size())); });
    resizeRows();
}

void Timeline::restoreRows(const Arrangement& project, const ProjectView& view)
{
    const auto& tracks = project.tracks;
    heights.clear();
    animatedHeights.clear();
    returningTrackViews.clear();
    hiddenTakes.clear();
    hiddenTrackIds.clear();
    trackFolders = view.trackFolders;
    legacyAutomationRows.clear();
    const auto hasTrack = [&](const juce::Uuid& id) {
        return std::any_of(tracks.begin(), tracks.end(), [&](const Track& track) { return track.id == id; });
    };
    for (const auto& id : view.hiddenTakes)
        if (const juce::Uuid track(id); hasTrack(track))
            hiddenTakes.insert(track);
    for (const auto& id : view.hiddenTracks)
        if (const juce::Uuid track(id); hasTrack(track))
            hiddenTrackIds.insert(track);
    for (const auto& [id, parameter] : view.automationRows)
        if (const juce::Uuid track(id); hasTrack(track) &&
            juce::isPositiveAndBelow(parameter, static_cast<int>(AutomationParameter::count)))
            legacyAutomationRows[track] |= automationLaneBit(static_cast<AutomationParameter>(parameter));
    for (size_t i = 0; i < std::min(tracks.size(), view.trackHeights.size()); ++i)
    {
        const auto height = restoredTrackHeight(view.trackHeights[i], view.usesCompactTrackLayout);
        if (height != collapsedTrackHeight)
            heights.emplace(tracks[i].id, height);
    }
    expandedHeight = view.expandedHeight > 0
        ? std::max(minimumExpandedTrackHeight, restoredTrackHeight(view.expandedHeight, view.usesCompactTrackLayout))
        : defaultExpandedTrackHeight;
    syncRows(project);
}

bool Timeline::isExpanded(int track) const
{
    return juce::isPositiveAndBelow(track, static_cast<int>(rowIds.size())) &&
           targetTrackHeight(track) >= minimumExpandedTrackHeight;
}

bool Timeline::setRowHeight(int track, int requested)
{
    if (!juce::isPositiveAndBelow(track, static_cast<int>(rowIds.size())))
        return false;
    const auto height = boundedTrackHeight(requested);
    if (!applyRowHeight(rowIds[static_cast<size_t>(track)], height))
        return false;
    resizeRows();
    return true;
}

bool Timeline::setRowHeights(std::span<const int> requested)
{
    if (requested.size() != rowIds.size()) return false;
    bool changed = false;
    for (size_t i = 0; i < rowIds.size(); ++i)
        changed |= applyRowHeight(rowIds[i], boundedTrackHeight(requested[i]));
    if (changed)
        resizeRows();
    return changed;
}

void Timeline::setSmallTrackIcons(bool enabled)
{
    if (std::exchange(smallTrackIcons, enabled) != enabled) resizeRows();
}

int Timeline::trackCount() const { return static_cast<int>(rowIds.size()); }

const juce::Uuid& Timeline::trackId(int track) const { return rowIds[static_cast<size_t>(track)]; }

void Timeline::setMasterRow(juce::Uuid before, int height)
{
    if (masterBefore == before && inlineMasterHeight == height) return;
    masterBefore = before;
    inlineMasterHeight = height;
    resizeRows();
}

int Timeline::masterRowTop() const { return inlineMasterTop; }

juce::Uuid Timeline::masterRowAnchor() const { return masterAnchor(); }

void Timeline::setAnalysisRows(std::set<juce::Uuid> rows)
{
    if (analysisRows == rows) return;
    analysisRows = std::move(rows);
    resizeRows();
}

const std::set<juce::Uuid>& Timeline::shownAnalysis() const { return analysisRows; }

int Timeline::analysisHeight(const juce::Uuid& id) const
{
    const auto found = analysisHeights.find(id);
    return found == analysisHeights.end() ? AnalysisPanelLayout::defaultHeight : found->second;
}

void Timeline::setAnalysisHeight(const juce::Uuid& id, int height)
{
    if (analysisHeight(id) == height) return;
    if (height == AnalysisPanelLayout::defaultHeight) analysisHeights.erase(id);
    else analysisHeights.insert_or_assign(id, height);
    resizeRows();
}

void Timeline::restoreAnalysisHeights(std::map<juce::Uuid, int> heights)
{
    analysisHeights = std::move(heights);
    resizeRows();
}

juce::Rectangle<int> Timeline::analysisBounds(int track) const
{
    if (!juce::isPositiveAndBelow(track, trackCount()) || trackHidden(track) || !analysisRows.contains(trackId(track))) return {};
    const auto height = analysisHeight(trackId(track));
    return {0, trackBottom(track) - height, getWidth(), height};
}

juce::Rectangle<int> Timeline::trackFamilyBounds(int row) const
{
    if (!juce::isPositiveAndBelow(row, trackCount()) || trackHidden(row)) return {};
    return {0, trackTop(row), getWidth(), trackBottom(row) - trackTop(row)};
}

std::vector<Timeline::LaneOrderRow> Timeline::laneOrderRows(int source) const
{
    std::vector<LaneOrderRow> lanes;
    const auto* folder = folderAt(source);
    if (!folder)
        for (const auto& placement : folderPlacements)
        {
            auto bottom = placement.y + placement.height;
            for (const auto row : placement.members)
                if (!trackHidden(row)) bottom = trackBottom(row);
            lanes.push_back({-1, placement.y, bottom, trackFolders[placement.index].id});
        }
    for (const auto row : displayedRows)
        if (folderAt(row) == folder)
            lanes.push_back({row, trackTop(row), trackBottom(row), trackId(row)});
    std::sort(lanes.begin(), lanes.end(), [](const auto& a, const auto& b) { return a.top < b.top; });
    if (source >= 0 && !folder && inlineMasterTop >= 0 && !lanes.empty() &&
        inlineMasterTop + inlineMasterHeight >= lanes.front().top)
    {
        const auto after = std::find_if(lanes.begin(), lanes.end(), [this](const auto& lane) {
            return lane.top >= inlineMasterTop;
        });
        lanes.insert(after, {-1, inlineMasterTop, inlineMasterTop + inlineMasterHeight, juce::Uuid::null()});
    }
    return lanes;
}

std::optional<juce::Uuid> Timeline::masterMoveAnchor(int direction) const
{
    const auto current = masterAnchor();
    std::vector<juce::Uuid> anchors;
    for (const auto& folder : trackFolders) anchors.push_back(folder.id);
    for (int row = 0; row < trackCount(); ++row)
        if (folderRows[static_cast<size_t>(row)] < 0 && (!trackHidden(row) || trackId(row) == current))
            anchors.push_back(trackId(row));
    const auto position = std::find(anchors.begin(), anchors.end(), current);
    const auto next = static_cast<int>(position - anchors.begin()) + direction;
    if (next < 0 || next > static_cast<int>(anchors.size())) return std::nullopt;
    return next == static_cast<int>(anchors.size()) ? juce::Uuid::null() : anchors[static_cast<size_t>(next)];
}

int Timeline::trackTop(int track) const
{
    return juce::isPositiveAndBelow(track, trackCount()) ? trackTops[static_cast<size_t>(track)] : rowsHeight;
}

int Timeline::trackHeight(int track) const
{
    if (trackHidden(track)) return 0;
    const auto frame = animatedHeights.find(trackId(track));
    return frame != animatedHeights.end() ? frame->second : targetTrackHeight(track);
}

int Timeline::nextViewHeight(int track) const
{
    return nextTrackViewHeight(targetTrackHeight(track), returningTrackViews.contains(trackId(track)), expandedHeight);
}

int Timeline::targetTrackHeight(int track) const
{
    const auto found = heights.find(trackId(track));
    return found == heights.end() ? collapsedTrackHeight : found->second;
}

bool Timeline::showAnimatedHeights(std::map<juce::Uuid, int> overrides)
{
    if (animatedHeights == overrides)
        return false;
    animatedHeights = std::move(overrides);
    resizeRows();
    return true;
}

bool Timeline::setPianoRollTrack(std::optional<juce::Uuid> track)
{
    if (pianoRollTrack == track)
        return false;
    pianoRollTrack = track;
    resizeRows();
    return true;
}

bool Timeline::setPianoRollHeight(int height)
{
    const auto next = juce::jlimit(PianoRoll::minimumHeight, PianoRoll::maximumHeight, height);
    if (std::exchange(midiEditorHeight, next) == next)
        return false;
    resizeRows();
    return true;
}

int Timeline::pianoRollHeight() const { return midiEditorHeight; }

void Timeline::saveExtraRows(ProjectView& view) const
{
    view.trackFolders = trackFolders;
    for (auto& folder : view.trackFolders)
        std::erase_if(folder.members, [&](const auto& id) { return std::find(rowIds.begin(), rowIds.end(), id) == rowIds.end(); });
    for (const auto& id : rowIds)
        if (const auto legacy = legacyAutomationRows.find(id); legacy != legacyAutomationRows.end())
            for (size_t lane = 0; lane < automationLaneCount; ++lane)
                if ((legacy->second & automationLaneBit(static_cast<AutomationParameter>(lane))) != 0)
                    view.automationRows.emplace_back(id.toString(), static_cast<int>(lane));
    for (const auto& track : hiddenTakes)
        view.hiddenTakes.push_back(track.toString());
    for (const auto& track : rowIds)
        if (hiddenTrackIds.contains(track)) view.hiddenTracks.push_back(track.toString());
}

int Timeline::pianoRollRow() const
{
    if (pianoRollTrack)
        if (const auto found = std::find(rowIds.begin(), rowIds.end(), *pianoRollTrack); found != rowIds.end())
            return static_cast<int>(found - rowIds.begin());
    return -1;
}

void Timeline::toggleTakes(int track)
{
    const auto& id = rowIds[static_cast<size_t>(track)];
    if (!hiddenTakes.erase(id)) hiddenTakes.insert(id);
    if (onLayoutChange) onLayoutChange();
}

int Timeline::takeLaneCount(int track) const
{
    const auto found = takeRows.find(track);
    return found == takeRows.end() ? 0 : static_cast<int>(found->second.size());
}

const std::set<int>& Timeline::visibleTakeLanes(int track) const
{
    static const std::set<int> empty;
    const auto found = takeRows.find(track);
    return found != takeRows.end() && !trackHidden(track) && !hiddenTakes.contains(trackId(track)) ? found->second : empty;
}

bool Timeline::showsTakes(int track) const { return !visibleTakeLanes(track).empty(); }

juce::Rectangle<int> Timeline::takeLaneBounds(int track, int lane) const
{
    const auto& lanes = visibleTakeLanes(track);
    const auto pos = lanes.find(lane);
    if (pos == lanes.end()) return {};
    const auto y = automationBottom(track) + static_cast<int>(std::distance(lanes.begin(), pos)) * takeHeight;
    return {0, y, getWidth(), takeHeight};
}

void Timeline::revealTakes(int track) { hiddenTakes.erase(rowIds[static_cast<size_t>(track)]); }

int Timeline::trackAt(int y) const
{
    const auto next = std::upper_bound(displayedRows.begin(), displayedRows.end(), y,
        [this](int position, int row) { return position < trackTop(row); });
    if (next == displayedRows.begin()) return -1;
    const auto row = *std::prev(next);
    return y < trackBottom(row) ? row : -1;
}

bool Timeline::isMidiRow(int track) const
{
    return juce::isPositiveAndBelow(track, trackCount()) && midiTracks[static_cast<size_t>(track)];
}

int Timeline::trackBottom(int row) const
{
    const auto committed = static_cast<int>(visibleTakeLanes(row).size());
    return automationBottom(row) + (committed + recordingLanes[static_cast<size_t>(row)]) * takeHeight +
        (analysisRows.contains(trackId(row)) ? analysisHeight(trackId(row)) : 0);
}

int Timeline::displayedPosition(int row) const
{
    const auto found = std::find(displayedRows.begin(), displayedRows.end(), row);
    return found == displayedRows.end() ? -1 : static_cast<int>(found - displayedRows.begin());
}

int Timeline::shiftedTrack(int row, int shift) const
{
    if (shift == 0) return row;
    const auto from = displayedPosition(row);
    const auto to = from + shift;
    return from >= 0 && juce::isPositiveAndBelow(to, static_cast<int>(displayedRows.size()))
        ? displayedRows[static_cast<size_t>(to)] : -1;
}

juce::Uuid Timeline::masterAnchor() const
{
    if (!masterBefore.isNull())
        for (const auto& folder : trackFolders)
            if (folder.contains(masterBefore)) return folder.id;
    return masterBefore;
}

void Timeline::resizeRows()
{
    trackTops.resize(rowIds.size());
    inlineLayouts.resize(rowIds.size());
    inlineMasterTop = -1;
    const auto anchor = masterAnchor();
    const auto placeMaster = [&] {
        inlineMasterTop = rowsHeight;
        rowsHeight += inlineMasterHeight;
    };
    rowsHeight = 0;
    displayedRows.clear();
    folderPlacements.clear();
    folderRows.assign(rowIds.size(), -1);
    std::vector<std::vector<int>> members(trackFolders.size());
    for (size_t folder = 0; folder < trackFolders.size(); ++folder)
        for (size_t row = 0; row < rowIds.size(); ++row)
            if (trackFolders[folder].contains(rowIds[row]))
            {
                folderRows[row] = static_cast<int>(folder);
                members[folder].push_back(static_cast<int>(row));
            }
    const auto placeTrack = [&](int row) {
        trackTops[static_cast<size_t>(row)] = rowsHeight;
        if (trackHidden(row)) return;
        layoutInlineLanes(row);
        displayedRows.push_back(row);
        rowsHeight = trackBottom(row);
    };
    const auto placeFolder = [&](size_t folder) {
        if (!anchor.isNull() && trackFolders[folder].id == anchor) placeMaster();
        const auto height = TrackFolderButton::heightFor(trackFolders[folder].size, smallTrackIcons);
        folderPlacements.push_back({folder, rowsHeight, height, std::move(members[folder])});
        rowsHeight += height;
        for (int member : folderPlacements.back().members) placeTrack(member);
    };
    for (size_t folder = 0; folder < members.size(); ++folder)
    {
        const auto& before = trackFolders[folder].beforeTrack;
        const auto row = before ? std::find(rowIds.begin(), rowIds.end(), *before) : rowIds.end();
        if (!before || (!before->isNull() &&
            (row == rowIds.end() || folderRows[static_cast<size_t>(row - rowIds.begin())] >= 0)))
            placeFolder(folder);
    }
    for (int row = 0; row < trackCount(); ++row)
        if (folderRows[static_cast<size_t>(row)] < 0)
        {
            for (size_t folder = 0; folder < members.size(); ++folder)
                if (trackFolders[folder].beforeTrack == trackId(row)) placeFolder(folder);
            if (!anchor.isNull() && trackId(row) == anchor) placeMaster();
            placeTrack(row);
        }
    for (size_t folder = 0; folder < members.size(); ++folder)
        if (trackFolders[folder].beforeTrack == juce::Uuid::null()) placeFolder(folder);
    if (!anchor.isNull() && inlineMasterTop < 0) placeMaster();
}

bool Timeline::applyRowHeight(const juce::Uuid& id, int height)
{
    if (height >= minimumExpandedTrackHeight)
        height = std::max(height, minimumInsertRackTrackHeight);
    const auto found = heights.find(id);
    const auto previous = found == heights.end() ? collapsedTrackHeight : found->second;
    if (previous == height)
        return false;
    if (returnsFromTrackViewExtreme(previous, height)) returningTrackViews.insert(id);
    else returningTrackViews.erase(id);
    if (height == collapsedTrackHeight)
        heights.erase(found);
    else
        heights[id] = height;
    return true;
}

juce::Rectangle<int> Timeline::clipBounds(const Clip& clip) const
{
    const auto frozen = frozenTracks[static_cast<size_t>(clip.track)];
    if (frozen != (clip.lane == Clip::frozenLane))
        return {};
    return mediaBounds(clip.track, clip.lane, clip.start, clip.end());
}

juce::Rectangle<int> Timeline::midiBounds(const MidiClip& clip, int track, TempoMap timing) const
{
    return mediaBounds(track, clip.takeLane, timing.timeAtQuarter(clip.beat), timing.timeAtQuarter(clip.end()));
}

juce::Rectangle<int> Timeline::mediaBounds(int track, int lane, double start, double end) const
{
    auto y = trackTop(track);
    auto height = trackHeight(track);
    if (lane > 0)
    {
        const auto bounds = takeLaneBounds(track, lane);
        if (bounds.isEmpty()) return {};
        y = bounds.getY();
        height = bounds.getHeight();
    }
    return {xAt(start), y + 6, std::max(3, xAt(end) - xAt(start)), height - 12};
}
}
