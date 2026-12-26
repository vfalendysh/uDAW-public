#include "Editor.h"
#include "../PlayheadDisplay.h"
#include "../SidebarLayout.h"

namespace studio::app
{
bool Editor::masterIsInline() const { return appPreferences.allowMasterLaneMove && !masterBefore.isNull(); }

int Editor::timelineAreaBottom() const
{
    if (timelineScrollbar.isVisible()) return timelineScrollbar.getBottom();
    return masterIsInline() ? viewport.getBottom() : masterOutput.getBottom() + shownMasterAnalysisHeight + shownMasterAutomationHeight;
}

void Editor::togglePinnedTracks(const std::vector<juce::Uuid>& ids)
{
    const auto unpin = std::all_of(ids.begin(), ids.end(), [this](const auto& id) { return pinnedTrackIds.contains(id); });
    std::erase_if(pinnedTrackIds, [this](const auto& id) { return trackIndex(id) < 0; });
    for (const auto& id : ids)
    {
        if (unpin) pinnedTrackIds.erase(id);
        else if (trackIndex(id) >= 0) pinnedTrackIds.insert(id);
    }
    updateControls();
    rememberProjectPanels();
}

void Editor::restorePinnedTracks(const ProjectView& view)
{
    pinnedTrackIds.clear();
    for (const auto& id : view.pinnedTracks) pinnedTrackIds.emplace(id);
    pinnedScrollRow = 0;
}

void Editor::refreshPinnedTracks(const Arrangement& project)
{
    std::vector<juce::Uuid> rows;
    for (const auto& track : project.tracks)
        if (pinnedTrackIds.contains(track.id)) rows.push_back(track.id);
    const auto changed = rows != pinnedOverviewRows;
    pinnedOverviewRows = std::move(rows);
    if (changed) resized();
    pinnedOverview.repaint();
}

void Editor::layoutPinnedTracks(juce::Rectangle<int>& area)
{
    const auto rowHeight = pinnedTrackRowHeight();
    const auto shown = std::min(static_cast<int>(pinnedOverviewRows.size()), std::max(0, area.getHeight() / (3 * rowHeight)));
    pinnedScrollRow = std::clamp(pinnedScrollRow, 0, static_cast<int>(pinnedOverviewRows.size()) - shown);
    auto strip = area.removeFromTop(shown * rowHeight);
    const auto scrolling = shown > 0 && shown < static_cast<int>(pinnedOverviewRows.size());
    pinnedScrollbar.setVisible(scrolling);
    if (scrolling)
    {
        auto gutter = strip.removeFromRight(12);
        pinnedScrollbar.setBounds(gutter);
        pinnedScrollbar.setRangeLimits(0, static_cast<double>(pinnedOverviewRows.size()), juce::dontSendNotification);
        pinnedScrollbar.setCurrentRange(pinnedScrollRow, shown, juce::dontSendNotification);
    }
    pinnedOverview.setBounds(strip);
    pinnedOverview.setVisible(shown > 0);
}

void Editor::paintPinnedTracks(juce::Graphics& g)
{
    const auto project = session.arrangement();
    const auto timing = project.timing();
    const auto left = headers.getRight();
    const auto offset = viewport.getViewPositionX();
    const auto rowHeight = pinnedTrackRowHeight();
    const bool smallIcons = appPreferences.smallTrackIcons;
    g.fillAll(panel);
    for (int y = 0; y < pinnedOverview.getHeight(); y += rowHeight)
    {
        const auto id = pinnedOverviewRows[static_cast<size_t>(pinnedScrollRow + y / rowHeight)];
        const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& item) { return item.id == id; });
        if (track == project.tracks.end()) continue;
        const auto row = static_cast<int>(track - project.tracks.begin());
        const auto tint = trackColour(*track);
        const auto area = juce::Rectangle<int>(0, y, pinnedOverview.getWidth(), rowHeight);
        g.setColour(grid);
        g.drawHorizontalLine(area.getY(), 0.0f, static_cast<float>(area.getWidth()));
        g.drawHorizontalLine(area.getBottom() - 1, 0.0f, static_cast<float>(area.getWidth()));
        g.drawVerticalLine(left - 1, static_cast<float>(y), static_cast<float>(area.getBottom()));
        g.drawVerticalLine(sidebar::selectionWidth, static_cast<float>(y), static_cast<float>(area.getBottom()));
        const bool selected = !masterSelected && timeline.isTrackSelected(row) &&
            (!focusedLane || dynamic_cast<const AnalysisLaneHeader*>(focusedLane.getComponent()) != nullptr);
        g.setColour(juce::Colour(0xff303236));
        g.fillRect(area.withWidth(sidebar::selectionWidth));
        if (selected)
        {
            g.setColour(isLightScheme() ? panel.overlaidWith(sidebar::selectionOverlay()) : panel.brighter(0.15f));
            g.fillRect(area.withWidth(left).withTrimmedLeft(sidebar::selectionWidth).reduced(smallTrackFrameWidth));
            sidebar::paintSelectionEdge(g, area, tint);
        }
        auto title = area.withWidth(left).withTrimmedRight(leftPanelPadding);
        if (smallIcons)
        {
            const auto badge = trackLaneBadgeBounds(rowHeight / 2, true).translated(sidebar::selectionWidth, y);
            drawBadgeFrame(g, badge, tint);
            drawBadgeGlyph(g, badge, track->badge, track->name.substring(0, 1).toUpperCase());
            title = title.withLeft(sidebar::selectionWidth + trackLaneTitleX(true));
        }
        else
        {
            g.setColour(tint);
            const auto pinX = static_cast<float>(sidebar::selectionWidth + leftPanelPadding + 4);
            const auto pinY = static_cast<float>(area.getCentreY());
            g.drawLine(pinX - 3, pinY - 4, pinX + 3, pinY - 4, 1.2f);
            g.drawVerticalLine(static_cast<int>(pinX), pinY - 4, pinY + 6);
            g.drawLine(pinX - 4, pinY + 1, pinX + 4, pinY + 1, 1.2f);
            title.removeFromLeft(sidebar::selectionWidth + leftPanelPadding + 13);
        }
        g.setColour(text);
        g.drawFittedText(track->name, title, juce::Justification::centredLeft, 1);
        const auto clips = area.withTrimmedLeft(left).reduced(leftPanelPadding);
        const juce::Graphics::ScopedSaveState clipPreview(g);
        if (!g.reduceClipRegion(clips)) continue;
        const auto drawClip = [&](double start, double end, bool muted) {
            const auto from = std::max(left, left + timeline.xAt(start) - offset);
            const auto to = std::min(area.getRight(), left + timeline.xAt(end) - offset);
            if (to <= from) return;
            g.setColour(tint.withAlpha(muted || track->mix.muted ? 0.27f : 0.76f));
            g.fillRoundedRectangle(static_cast<float>(from), static_cast<float>(clips.getY()), static_cast<float>(to - from),
                                   static_cast<float>(clips.getHeight()), 2.0f);
        };
        for (const auto& clip : project.clips)
            if (clip.track == row && clip.lane <= 0) drawClip(clip.start, clip.end(), clip.muted);
        for (const auto& clip : project.midiClips)
            if (clip.track == id && clip.takeLane == 0)
                drawClip(timing.timeAtQuarter(clip.beat), timing.timeAtQuarter(clip.end()), clip.muted);
    }
    const auto playhead = left + timeline.xAt(timeline.playheadPosition) - offset;
    g.reduceClipRegion(left, 0, pinnedOverview.getWidth() - left, pinnedOverview.getHeight());
    paintPlayhead(g, playhead, pinnedOverview.getHeight(), timeline.playheadAppearance);
}

int Editor::pinnedTrackRowHeight() const
{
    return trackLaneBadgeSize + 2 * laneFrameInset;
}
}
