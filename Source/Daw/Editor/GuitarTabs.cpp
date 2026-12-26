#include "Editor.h"
#include "../GuitarTabLane.h"
#include "../GuitarTabSource.h"

namespace studio::app
{
bool Editor::guitarTabsVisible(int row) const
{
    if (!juce::isPositiveAndBelow(row, timeline.trackCount())) return false;
    const auto found = guitarTabLanes.find(timeline.trackId(row));
    return found != guitarTabLanes.end() && found->second->tabsShown;
}

bool Editor::musicScoreVisible(int row) const
{
    if (!juce::isPositiveAndBelow(row, timeline.trackCount())) return false;
    const auto found = guitarTabLanes.find(timeline.trackId(row));
    return found != guitarTabLanes.end() && found->second->scoreShown;
}

void Editor::toggleGuitarTabs(int row) { toggleNotation(row, false); }
void Editor::toggleMusicScore(int row) { toggleNotation(row, true); }

void Editor::toggleNotation(int row, bool score)
{
    if (!juce::isPositiveAndBelow(row, timeline.trackCount()) || projectOpenJob) return;
    const auto id = timeline.trackId(row);
    const bool opening = !(score ? musicScoreVisible(row) : guitarTabsVisible(row));
    if (!guitarTabLanes.contains(id))
    {
        const auto project = session.arrangement();
        if (session.hasRecording() || !guitartab::available(project, row) ||
            project.tracks[static_cast<size_t>(row)].id != id) return;
        if (!guitarTabWorkers) guitarTabWorkers = std::make_unique<juce::ThreadPool>(2);
        auto lane = std::make_shared<guitartab::Lane>(*guitarTabWorkers);
        lane->tabsShown = false;
        for (auto* h : {&lane->header, &lane->scoreHeader})
        {
            h->select = [this, id] {
                const int owner = trackIndex(id);
                if (owner < 0) return;
                if (masterSelected || timeline.selectedTrack != owner || timeline.hasMultipleTracksSelected())
                    timeline.select(-1, owner);
                else if (focusedLane)
                    focusChildLane(nullptr);
            };
            h->menuRequested = [this, id] {
                if (const int owner = trackIndex(id); owner >= 0) showTrackMenu(owner);
            };
            h->close = [this, id, isScore = h == &lane->scoreHeader] {
                const int owner = trackIndex(id);
                if (isScore ? musicScoreVisible(owner) : guitarTabsVisible(owner)) toggleNotation(owner, isScore);
            };
            h->scroll = [this](const juce::MouseWheelDetails& wheel) {
                viewport.setViewPosition(viewport.getViewPositionX(),
                    viewport.getViewPositionY() - juce::roundToInt(wheel.deltaY * 180));
            };
            headers.addChildComponent(*h);
        }
        lane->header.showSheet = [this, id] {
            const auto found = guitarTabLanes.find(id);
            const auto owner = trackIndex(id);
            if (found == guitarTabLanes.end() || owner < 0 || projectOpenJob) return;
            const auto current = session.arrangement();
            if (juce::isPositiveAndBelow(owner, static_cast<int>(current.tracks.size())) &&
                current.tracks[static_cast<size_t>(owner)].id == id)
                found->second->showSheet(*this, current.tracks[static_cast<size_t>(owner)].name);
        };
        lane->repaintRow = [this, id] {
            const int owner = trackIndex(id);
            for (auto area : {timeline.guitarTabBounds(owner), timeline.musicScoreBounds(owner)})
                if (!area.isEmpty()) timeline.repaint(area);
        };
        guitarTabLanes.emplace(id, std::move(lane));
    }
    auto& lane = *guitarTabLanes.at(id);
    if (score) lane.scoreShown = opening;
    else lane.setTabsShown(opening);
    if (!lane.scoreShown && !lane.tabsShown) guitarTabLanes.erase(id);

    focusChildLane(nullptr);
    updateControls();
    fitTimeline();
    timeline.repaint();
    if (opening)
    {
        const auto bounds = score ? timeline.musicScoreBounds(row) : timeline.guitarTabBounds(row);
        if (!bounds.isEmpty()) scrollTimelineRowsIntoView(bounds.getY(), bounds.getBottom());
    }
}

void Editor::syncGuitarTabs(const Arrangement& project)
{
    std::set<juce::Uuid> tabs, scores;
    std::erase_if(guitarTabLanes, [&](const auto& entry) {
        const auto row = trackIndex(entry.first);
        if (!juce::isPositiveAndBelow(row, static_cast<int>(project.tracks.size()))) return true;
        const auto& track = project.tracks[static_cast<size_t>(row)];
        if (track.isGroup || (track.isMidi && track.drumKit)) return true;
        if (entry.second->tabsShown) tabs.insert(entry.first);
        if (entry.second->scoreShown) scores.insert(entry.first);
        return false;
    });
    timeline.setNotationTracks(std::move(tabs), std::move(scores));
    for (const auto& [id, lane] : guitarTabLanes)
    {
        const auto row = trackIndex(id);
        lane->sync(project, row, trackHeaders[static_cast<size_t>(row)]->childLaneTint());
    }
}

void Editor::layoutGuitarTabs()
{
    for (const auto& [id, lane] : guitarTabLanes)
    {
        const auto row = trackIndex(id);
        const auto place = [&](guitartab::Header& header, juce::Rectangle<int> bounds) {
            header.setVisible(!bounds.isEmpty());
            if (bounds.isEmpty()) return;
            const auto indent = trackHeaderIndent(row);
            header.setContinues(bounds.getBottom() < timeline.trackFamilyBounds(row).getBottom());
            header.setSmallTrackIcon(appPreferences.smallTrackIcons);
            header.setBounds(indent, bounds.getY() - viewport.getViewPositionY(), headers.getWidth() - indent, bounds.getHeight());
        };
        place(lane->header, timeline.guitarTabBounds(row));
        place(lane->scoreHeader, timeline.musicScoreBounds(row));
    }
}

void Editor::connectGuitarTabs()
{
    timeline.paintGuitarTab = [this](juce::Graphics& g, int row, juce::Rectangle<int> area, TempoMap map, double scale) {
        const auto found = guitarTabLanes.find(timeline.trackId(row));
        if (found != guitarTabLanes.end())
            found->second->paint(g, area, map, scale, viewport.getViewArea());
    };
    timeline.paintMusicScore = [this](juce::Graphics& g, int row, juce::Rectangle<int> area, TempoMap map, double scale) {
        const auto found = guitarTabLanes.find(timeline.trackId(row));
        if (found != guitarTabLanes.end())
            found->second->paintScore(g, area, map, scale, viewport.getViewArea());
    };
}
}
