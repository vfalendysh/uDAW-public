#include "Editor.h"
#include "../Application/AppHelpers.h"

namespace studio::app
{
void Editor::animateLayout(double time)
{
    const bool movesPanels = museMotion.has_value() || mixerMotion.has_value() || masterMotion.has_value();
    bool mixerFinished = false;
    if (mixerMotion)
    {
        mixerProgress = mixerMotion->valueAt(time);
        if (mixerMotion->finished(time))
        {
            mixerMotion.reset();
            setMixerComponentsVisible(mixerOpen);
            mixerFinished = true;
        }
    }
    if (museMotion)
    {
        museProgress = museMotion->valueAt(time);
        if (museMotion->finished(time))
        {
            museMotion.reset();
            muse.setVisible(museButton.getToggleState());
        }
    }
    if (masterMotion)
    {
        if (masterMotion->finished(time))
        {
            masterMotion.reset();
            animatedMasterHeight.reset();
        }
        else
            animatedMasterHeight = juce::roundToInt(masterMotion->valueAt(time));
    }
    std::erase_if(trackMotions, [time](const auto& entry) { return entry.second.finished(time); });
    std::map<juce::Uuid, int> heights;
    for (const auto& [track, motion] : trackMotions)
        heights[track] = juce::roundToInt(motion.valueAt(time));
    const bool tracksChanged = timeline.showAnimatedHeights(std::move(heights));
    if (movesPanels)
        resized();
    else if (tracksChanged)
        fitTimeline();
    if (mixerFinished)
        mixerView.revealMasterEqualizer();
    if (trackMotions.empty() && trackToReveal)
    {
        for (int i = 0; i < timeline.trackCount(); ++i)
            if (timeline.trackId(i) == *trackToReveal && timeline.isExpanded(i))
                scrollTrackIntoView(i);
        trackToReveal.reset();
    }
    if (!museMotion && !mixerMotion && !masterMotion && trackMotions.empty())
        layoutTimer.stop();
}

void Editor::finishLayoutAnimation()
{
    if (museMotion || mixerMotion || masterMotion || !trackMotions.empty())
        animateLayout(juce::Time::getMillisecondCounterHiRes() + LayoutMotion::durationMs);
}

bool Editor::resizeMaster(int height, bool animate)
{
    if (session.hasRecording())
        return false;
    const auto next = boundedTrackHeight(height);
    if (next == masterHeight && (animate || !masterMotion))
        return false;
    const auto shown = animatedMasterHeight.value_or(masterHeight);
    returningMasterView = returnsFromTrackViewExtreme(masterHeight, next);
    masterHeight = next;
    if (animate && appPreferences.smoothAnimation && shown != next)
    {
        masterMotion = LayoutMotion{static_cast<double>(shown), static_cast<double>(next), juce::Time::getMillisecondCounterHiRes()};
        layoutTimer.start();
        animateLayout(masterMotion->started);
    }
    else
    {
        masterMotion.reset();
        animatedMasterHeight.reset();
        resized();
    }
    return true;
}

void Editor::toggleDisplayOption(bool AppPreferences::Settings::* option)
{
    auto& enabled = appPreferences.*option;
    enabled = !enabled;
    if (!preferences.saveDisplayOption(option, enabled)) setStatus("Could not save settings.");
    masterHeader.setSmallTrackIcon(appPreferences.smallTrackIcons);
    for (auto& header : trackHeaders) header->setSmallTrackIcon(appPreferences.smallTrackIcons);
    resized();
    updateControls();
    repaint();
}

void Editor::setAllTrackViewHeights(TrackHeightAction action)
{
    if (session.hasRecording())
        return;
    const auto top = viewport.getViewPositionY();
    const auto first = timeline.trackAt(top);
    const auto within = first >= 0 ? top - timeline.trackTop(first) : 0;
    using Action = TrackHeightAction;
    const auto target = [action](int current, int expanded) {
        switch (action)
        {
            case Action::superCompact: return superCompactTrackHeight;
            case Action::compact: return compactTrackHeight;
            case Action::standard: return collapsedTrackHeight;
            case Action::expanded: return expanded;
            case Action::larger:
                if (current <= superCompactTrackHeight) return compactTrackHeight;
                if (current < collapsedTrackHeight) return collapsedTrackHeight;
                return current < minimumExpandedTrackHeight ? expanded : current;
            case Action::smaller:
                if (current >= minimumExpandedTrackHeight) return collapsedTrackHeight;
                if (current >= collapsedTrackHeight) return compactTrackHeight;
                return superCompactTrackHeight;
        }
        return current;
    };
    const auto began = juce::Time::getMillisecondCounterHiRes();
    const auto expanded = std::max(timeline.expandedHeight, minimumInsertRackTrackHeight);
    std::vector<int> heights;
    heights.reserve(static_cast<size_t>(timeline.trackCount()));
    for (int i = 0; i < timeline.trackCount(); ++i)
    {
        // Repeated clicks step from the destination, even during an animation.
        const auto previous = timeline.targetTrackHeight(i);
        const auto next = target(previous, expanded);
        heights.push_back(next);
        if (appPreferences.smoothAnimation && next != previous && !timeline.trackHidden(i))
            trackMotions.insert_or_assign(timeline.trackId(i), LayoutMotion{
                static_cast<double>(timeline.trackHeight(i)),
                static_cast<double>(next), began});
    }
    auto folders = timeline.folders();
    bool foldersChanged = false;
    for (auto& folder : folders)
    {
        using Size = TrackFolder::Size;
        const auto current = folder.size == Size::superCompact ? superCompactTrackHeight :
                             folder.size == Size::compact ? compactTrackHeight : collapsedTrackHeight;
        const auto height = target(current, collapsedTrackHeight);
        const auto next = height == superCompactTrackHeight ? Size::superCompact :
                          height == compactTrackHeight ? Size::compact : Size::standard;
        foldersChanged |= std::exchange(folder.size, next) != next;
    }
    if (foldersChanged)
    {
        session.syncTrackFolders(folders);
        timeline.updateFolders(std::move(folders));
    }
    const auto tracksChanged = timeline.setRowHeights(heights);
    const auto automationChanged = (action == Action::compact || action == Action::superCompact) &&
                                   session.setAutomationLanesCompact(timeline.automationVisibility(), true);
    const auto masterChanged = resizeMaster(target(masterHeight, minimumExpandedTrackHeight), true);
    if (!trackMotions.empty())
    {
        layoutTimer.start();
        animateLayout(began);
    }
    if (!tracksChanged && !masterChanged && !automationChanged && !foldersChanged)
        return;
    if (automationChanged)
    {
        refreshDirty();
        syncAutomationHeaders(session.arrangement(), false);
    }
    if (!masterChanged)
        fitTimeline();
    if (first >= 0)
        viewport.setViewPosition(viewport.getViewPositionX(), timeline.trackTop(first) +
            std::min(within, timeline.trackHeight(first) - 1));
    layoutHeaders();
    if (foldersChanged) rememberProjectPanels();
}

void Editor::zoom(int direction)
{
    const auto left = viewport.getViewPositionX();
    const auto width = viewport.getViewWidth();
    const auto playheadX = timeline.xAt(session.position());
    const auto anchorX = juce::isPositiveAndBelow(playheadX - left, width) ? playheadX : left + width / 2;
    const auto anchor = timeline.timeAt(anchorX);
    const auto old = timeline.pixelsPerSecond;
    timeline.pixelsPerSecond = std::clamp(old * (direction > 0 ? 1.35 : 1.0 / 1.35),
                                          Timeline::minimumPixelsPerSecond, Timeline::maximumPixelsPerSecond);
    bar.scale = timeline.pixelsPerSecond;
    if (overrideLane.isVisible())
        overrideLane.update(bar.timing(), timeline.pixelsPerSecond, viewport.getViewPositionX());
    fitTimeline();
    viewport.setViewPosition(std::max(0, timeline.xAt(anchor) - (anchorX - left)), viewport.getViewPositionY());
    bar.repaint();
    if (chordLane.isVisible())
        chordLane.update(session.arrangement(), timeline.pixelsPerSecond, viewport.getViewPositionX());
}

void Editor::cycleTrackView(int index)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(trackHeaders.size()))) return;
    setTrackViewHeight(index, timeline.nextViewHeight(index));
}

void Editor::setTrackViewHeight(int index, int height)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(trackHeaders.size())))
        return;
    const auto top = viewport.getViewPositionY();
    const auto rowTop = timeline.trackTop(index);
    const auto oldHeight = timeline.trackHeight(index);
    if (!timeline.setRowHeight(index, height))
        return;
    if (const auto target = timeline.targetTrackHeight(index); appPreferences.smoothAnimation && oldHeight != target)
    {
        const auto started = juce::Time::getMillisecondCounterHiRes();
        trackMotions.insert_or_assign(timeline.trackId(index), LayoutMotion{static_cast<double>(oldHeight), static_cast<double>(target), started});
        trackToReveal = timeline.trackId(index);
        layoutTimer.start();
        animateLayout(started);
        return;
    }
    fitTimeline();
    const auto adjustedTop = top >= rowTop + oldHeight ? top + timeline.trackHeight(index) - oldHeight : top;
    viewport.setViewPosition(viewport.getViewPositionX(), adjustedTop);
    if (timeline.isExpanded(index) && rowTop < top + viewport.getViewHeight())
        scrollTrackIntoView(index);
    layoutHeaders();
}

void Editor::scrollTrackIntoView(int track)
{
    const auto y = timeline.trackTop(track);
    scrollTimelineRowsIntoView(y, y + timeline.trackHeight(track));
}

void Editor::scrollTimelineRowsIntoView(int y, int bottom)
{
    const auto top = viewport.getViewPositionY();
    if (y < top)
        viewport.setViewPosition(viewport.getViewPositionX(), y);
    else if (bottom > top + viewport.getViewHeight())
        viewport.setViewPosition(viewport.getViewPositionX(), std::min(y, bottom - viewport.getViewHeight()));
}
}
