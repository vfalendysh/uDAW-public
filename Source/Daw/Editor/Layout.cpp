#include "Editor.h"
#include "ConsoleHost.h"
#include "../SidebarLayout.h"
#include "../GuitarTabHeader.h"

namespace studio::app
{
namespace
{
constexpr int quickActionInset = leftPanelPadding / 2;
constexpr int tracksHeaderHeight = std::max(rulerHeight, channelButtonSize + 2 * quickActionInset);

void drawRulerHeader(juce::Graphics& g, juce::Rectangle<int> row, bool smallIcons,
                     TrackIcon::Kind symbol, const juce::String& title, juce::Colour tint)
{
    g.setColour(trackLaneHeaderColour(tint));
    g.fillRect(row);
    g.setColour(grid.interpolatedWith(secondary, 0.32f));
    g.drawRect(row);

    const auto badge = trackLaneBadgeBounds(row.getCentreY(), smallIcons).translated(row.getX(), 0);
    drawBadgeFrame(g, badge, tint);
    const auto centre = badge.getCentre().toFloat();
    if (symbol == TrackIcon::Kind::curveStepped)
    {
        juce::Path step;
        step.startNewSubPath(centre.x - 7, centre.y + 5);
        step.lineTo(centre.x, centre.y + 5);
        step.lineTo(centre.x, centre.y - 5);
        step.lineTo(centre.x + 7, centre.y - 5);
        g.strokePath(step, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else
    {
        for (int note = -1; note <= 1; ++note)
        {
            const auto x = centre.x + 5.0f * note;
            const auto y = centre.y + 2.0f - 3.0f * note;
            g.fillEllipse(x - 2.5f, y - 1.8f, 4.7f, 3.6f);
            g.drawLine(x + 1.5f, y, x + 1.5f, y - 6, 1.4f);
        }
    }

    g.setColour(text);
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawFittedText(title, row.withLeft(row.getX() + trackLaneTitleX(smallIcons)).withTrimmedRight(leftPanelPadding),
                     juce::Justification::centredLeft, 1);
}
}

void Editor::paint(juce::Graphics& g)
{
    g.fillAll(panel);
    // Continue the folder's outer frame behind the indented member rows.
    const auto edge = headers.getBounds().withWidth(smallTrackFrameWidth);
    if (g.clipRegionIntersects(edge))
    {
        g.setColour(grid);
        for (const auto& folder : timeline.folderLayout())
            for (const int row : folder.members)
            {
                const auto family = timeline.trackFamilyBounds(row);
                if (!family.isEmpty())
                    g.fillRect(edge.getIntersection(family.withX(edge.getX()).translated(0, edge.getY() - viewport.getViewPositionY())));
            }
    }
    g.setColour(secondary);
    g.setFont(12);
    constexpr int labelPadding = 8;
    g.drawText(tr("TRACKS"), labelPadding, bar.getY(), headers.getRight() - 2 * labelPadding, tracksHeaderHeight, juce::Justification::centredLeft);
    if (overrideLane.isVisible())
        drawRulerHeader(g, overrideLane.getBounds().withX(0).withWidth(headers.getRight()), appPreferences.smallTrackIcons,
                        TrackIcon::Kind::curveStepped, tr("Override track"), juce::Colour(0xff5b62a9));
    if (chordLane.isVisible())
        drawRulerHeader(g, chordLane.getBounds().withX(0).withWidth(headers.getRight()), appPreferences.smallTrackIcons,
                        TrackIcon::Kind::scaleNotes, tr("Chord track"), interfaceColours.active);
    if (mixerView.isVisible())
    {
        const auto bounds = mixerView.getBounds();
        g.setColour(mixerBackgroundColour());
        g.fillRect(0, bounds.getY(), getWidth(), bounds.getHeight());
    }
}

void Editor::mouseDown(const juce::MouseEvent& event)
{
    const auto* source = event.eventComponent;
    if (source == &headers || source == &timeline || headers.isParentOf(source) || timeline.isParentOf(source))
    {
        if (event.mods.isLeftButtonDown() && !event.mods.isPopupMenu())
            selectLaneAt(event.getEventRelativeTo(this).y);
        return;
    }
    if (!event.mods.isPopupMenu()) return;
    if (bar.getBounds().withX(0).withWidth(headers.getRight()).contains(event.getPosition()))
        return showTrackMenu(MixerView::backgroundChannel);
    if (!mixerOpen || !mixerView.isVisible()) return;
    const auto bounds = mixerView.getBounds();
    const auto left = juce::Rectangle<int>(0, bounds.getY(), bounds.getX(), bounds.getHeight());
    if (left.contains(event.getEventRelativeTo(this).getPosition()))
        showTrackMenu(MixerView::backgroundChannel, true);
}

void Editor::paintArrangementOverlay(juce::Graphics& g)
{
    g.setColour(grid.interpolatedWith(accent, 0.32f));
    const auto transportDividerY = appPreferences.transportAtBottom ? transportEdge : transportEdge - 1;
    g.fillRect(0, transportDividerY, getWidth(), 1);
    if (songOverview.isVisible())
    {
        const auto dividerY = appPreferences.transportAtBottom ? songOverview.getY() - leftPanelPadding - 1
                                                              : songOverview.getBottom() + leftPanelPadding;
        g.fillRect(0, dividerY, getWidth(), 1);
        g.fillRect(sidebar::selectionWidth, songOverview.getY() - leftPanelPadding,
                   smallTrackFrameWidth, songOverview.getHeight() + 2 * leftPanelPadding);
    }

    if (pinnedOverview.isVisible())
    {
        const auto bounds = pinnedOverview.getBounds().getUnion(pinnedScrollbar.isVisible()
            ? pinnedScrollbar.getBounds() : pinnedOverview.getBounds());
        g.fillRect(bounds.getX(), bounds.getY(), bounds.getWidth(), 1);
        g.fillRect(bounds.getX(), bounds.getBottom() - 1, bounds.getWidth(), 1);
        if (appPreferences.smallTrackIcons)
            g.fillRect(bounds.getX(), bounds.getY(), smallTrackFrameWidth, bounds.getHeight());
    }

    const auto mixerBounds = mixerView.getBounds();
    const auto showMixerDivider = mixerView.isVisible() && !mixerBounds.isEmpty();
    if (showMixerDivider)
    {
        const auto* side = visibleSidePanel();
        const auto width = side ? side->getX() : arrangementNavigator.isVisible() ? arrangementNavigator.getX() : getWidth();
        g.fillRect(0, mixerBounds.getY(), width, 1);
        g.fillRect(sidebar::selectionWidth, mixerBounds.getY(), smallTrackFrameWidth, mixerBounds.getHeight());
    }

    const auto dividerBottom = showMixerDivider ? mixerBounds.getBottom() :
        muse.isVisible() ? muse.getBottom() : timelineAreaBottom();
    g.setColour(trackSidebarDivider.highlighted() ? accent : grid.interpolatedWith(secondary, 0.32f));
    g.fillRect(viewport.getX() - 1, bar.getY(), 2, dividerBottom - bar.getY());
    paintTrackSelection(g);
    paintFolderLinks(g);
    if (trackLaneDrag) paintTrackLaneDrag(g);
    if (inlineDrag) paintInlineDrag(g);
    if (trackMarquee)
    {
        const auto first = trackMarquee->anchor.translated(0, -viewport.getViewPositionY());
        const auto last = trackMarquee->cursor;
        const auto bounds = juce::Rectangle<int>::leftTopRightBottom(
            std::min(first.x, last.x), std::min(first.y, last.y), std::max(first.x, last.x) + 1, std::max(first.y, last.y) + 1);
        const auto box = bounds.expanded(1).getIntersection(headers.getLocalBounds()).translated(headers.getX(), headers.getY());
        g.setColour(accent.withAlpha(0.14f));
        g.fillRect(box);
        g.setColour(accent.withAlpha(0.82f));
        g.drawRect(box);
    }
}

void Editor::focusChildLane(juce::Component* header)
{
    if (header && focusedLane.getComponent() == header) return;
    focusedLane = header;
    const auto region = headers.getBounds().withLeft(0).withRight(viewport.getRight());
    repaint(region.withBottom(std::max(region.getBottom(), masterOutput.getBottom() + shownMasterAnalysisHeight + shownMasterAutomationHeight)));
    pinnedOverview.repaint();
}

void Editor::selectLaneAt(int y)
{
    // A child keeps its track as the edit target. Use the live component for
    // the highlight so a resize, scroll or reorder cannot leave stale bounds.
    const int localY = y - headers.getY();
    for (auto* child : headers.getChildren())
    {
        if (!child->isVisible() || localY < child->getY() || localY >= child->getBottom()) continue;
        if (dynamic_cast<TrackHeader*>(child) || dynamic_cast<TrackFolderButton*>(child))
            break;
        if (auto* tab = dynamic_cast<guitartab::Header*>(child))
        {
            if (tab->select) tab->select();
            return;
        }
        if (child == &pianoRoll.noteNames())
        {
            // Use the owner's existing group outline. Selecting through selectTrack()
            // here would take keyboard focus away from the keys and note editor.
            const int row = timeline.pianoRollRow();
            if (row < 0) return;
            if (masterSelected || timeline.selectedTrack != row || timeline.hasMultipleTracksSelected())
            {
                if (pianoRollClip) timeline.selectMidi(*pianoRollClip, row);
                else timeline.select(-1, row);
            }
            else if (focusedLane) focusChildLane(nullptr);
            return;
        }
        focusChildLane(child);
        return;
    }
    focusChildLane(nullptr);
}

bool Editor::hasIndividualLaneFocus() const
{
    const auto* focused = focusedLane.getComponent();
    return focused && focused->isVisible() && !dynamic_cast<const AnalysisLaneHeader*>(focused);
}

bool Editor::isHeaderSelected(int index) const
{
    if (hasIndividualLaneFocus()) return false;
    return index < 0 ? masterSelected : !masterSelected && timeline.isTrackSelected(index);
}

void Editor::paintTrackSelection(juce::Graphics& g) const
{
    const auto strip = [](juce::Rectangle<int> bounds) {
        return bounds.withX(0).withWidth(sidebar::selectionWidth);
    };
    const auto tintHeader = [&](const juce::Component& header) {
        // Track headers paint their selected fill underneath the controls.
        if (dynamic_cast<const TrackHeader*>(&header)) return;
        const auto bounds = getLocalArea(&header, header.getLocalBounds());
        const juce::Graphics::ScopedSaveState rowClip(g);
        // Tint the header without covering the frame, buttons or timeline content.
        if (!g.reduceClipRegion(bounds.reduced(smallTrackFrameWidth))) return;
        // Cut out only the painted faces. Square holes expose the unselected
        // background at the rounded corners of badges and channel actions.
        juce::Path background;
        background.setUsingNonZeroWinding(false);
        background.addRectangle(bounds);
        for (auto* child : header.getChildren())
        {
            if (!child->isVisible() || !dynamic_cast<juce::Button*>(child)) continue;
            auto face = child->getBounds().translated(bounds.getX(), bounds.getY()).toFloat().reduced(0.5f);
            if (dynamic_cast<TrackBadgeButton*>(child))
                background.addRoundedRectangle(face.expanded(0.5f), std::min(9.0f, face.getHeight() * 0.25f) + 0.5f);
            else
                background.addRoundedRectangle(face, 4.0f);
        }
        g.setColour(sidebar::selectionOverlay());
        g.fillPath(background);
    };
    const auto idle = juce::Colour(0xff303236);
    g.setColour(idle);
    if (mixerView.isVisible())
        g.fillRect(strip(mixerView.getBounds()));
    if (muse.isVisible())
        g.fillRect(strip(muse.getBounds()));
    if (songOverview.isVisible())
        g.fillRect(strip(songOverview.getBounds().expanded(0, leftPanelPadding)));
    if (timelineScrollbar.isVisible())
    {
        // The timeline scrollbar starts at the divider. Continue the sidebar
        // across its empty left end for both pinned and inline Master layouts.
        auto gutter = timelineScrollbar.getBounds().withLeft(0).withRight(viewport.getX());
        g.fillRect(gutter.removeFromLeft(sidebar::selectionWidth));
        g.setColour(grid);
        g.fillRect(gutter.removeFromRight(smallTrackFrameWidth));
        g.setColour(mixerView.isVisible() ? mixerBackgroundColour() : panel);
        g.fillRect(gutter);
    }
    const auto* focused = focusedLane.getComponent();
    if (focused && !focused->isVisible()) focused = nullptr;
    // Signal Analysis and the Piano Roll use the owner group. Other child
    // lanes can still be edited with an individual highlight.
    const bool individual = hasIndividualLaneFocus();
    const auto outline = [&](const juce::Component& header, int height, juce::Colour colour) {
        const auto bounds = getLocalArea(&header, header.getLocalBounds());
        const auto group = bounds.withLeft(0).withRight(viewport.getRight()).withHeight(height);
        if (!group.isEmpty() && g.clipRegionIntersects(group))
            sidebar::paintSelectionEdge(g, group, colour);
    };
    const auto markMaster = [&] {
        if (!masterSelected || !masterHeader.isVisible()) return;
        outline(masterHeader, masterHeader.getHeight() + shownMasterAnalysisHeight + shownMasterAutomationHeight, masterHeader.childLaneTint());
        if (const auto it = analysisLanes.find(juce::Uuid::null());
            shownMasterAnalysisHeight > 0 && it != analysisLanes.end() && it->second->header.isVisible())
            tintHeader(it->second->header);
        for (size_t i = 0; i < masterPlots.size(); ++i)
            if (const auto lane = automationHeaders.find({juce::Uuid::null(), static_cast<AutomationParameter>(i)});
                lane != automationHeaders.end() && lane->second->isVisible())
                tintHeader(*lane->second);
    };
    if (!masterIsInline())
    {
        g.setColour(idle);
        g.fillRect(strip(masterHeader.getBounds()).withHeight(masterHeader.getHeight() + shownMasterAnalysisHeight + shownMasterAutomationHeight));
        if (!individual) markMaster();
        else if (masterSelected && focused->getParentComponent() == this)
        {
            outline(*focused, focused->getHeight(), masterHeader.childLaneTint());
            tintHeader(*focused);
        }
    }
    const juce::Graphics::ScopedSaveState clip(g);
    if (!g.reduceClipRegion(headers.getBounds().withLeft(0).withRight(viewport.getRight()))) return;
    g.setColour(idle);
    g.fillRect(strip(headers.getBounds()));
    if (!g.reduceClipRegion(laneDropArea().withLeft(0))) return;
    if (individual)
    {
        if (focused->getParentComponent() == &headers)
        {
            const int owner = timeline.trackAt(focused->getBounds().getCentreY() + viewport.getViewPositionY());
            const auto colour = masterSelected ? masterHeader.childLaneTint() :
                juce::isPositiveAndBelow(owner, static_cast<int>(trackHeaders.size()))
                ? trackHeaders[static_cast<size_t>(owner)]->childLaneTint() : accent;
            outline(*focused, focused->getHeight(), colour);
            tintHeader(*focused);
        }
        return;
    }
    if (masterSelected)
    {
        if (masterIsInline()) markMaster();
        return;
    }
    // Outline the full family even when its top is scrolled offscreen. Tint
    // each visible header separately to preserve the normal lane dividers.
    for (size_t i = 0; i < trackHeaders.size(); ++i)
    {
        const int row = static_cast<int>(i);
        if (trackHeaders[i]->isVisible() && timeline.isTrackSelected(row))
            outline(*trackHeaders[i], timeline.trackFamilyBounds(row).getHeight(), trackHeaders[i]->childLaneTint());
    }
    if (!g.clipRegionIntersects(headers.getBounds())) return;
    for (auto* header : headers.getChildren())
    {
        if (!header->isVisible() || !headers.getLocalBounds().intersects(header->getBounds())) continue;
        const auto row = timeline.trackAt(header->getBounds().getCentreY() + viewport.getViewPositionY());
        if (row >= 0 && timeline.isTrackSelected(row)) tintHeader(*header);
    }
}

void Editor::paintFolderLinks(juce::Graphics& g) const
{
    const auto& folders = timeline.folderLayout();
    if (folders.empty()) return;
    const juce::Graphics::ScopedSaveState saved(g);
    if (!g.reduceClipRegion(headers.getBounds())) return;
    const auto origin = headers.getPosition();
    constexpr int line = 2;
    const int stem = origin.x + smallTrackFrameWidth + (leftPanelPadding - line) / 2;
    g.setColour(secondary.interpolatedWith(accent, 0.45f));
    for (size_t i = 0; i < folders.size() && i < folderHeaders.size(); ++i)
    {
        const auto& placement = folders[i];
        if (timeline.folders()[placement.index].collapsed) continue;
        const auto& folder = *folderHeaders[i];
        const auto badge = folder.badgeBounds().translated(origin.x, origin.y + folder.getY());
        const int top = badge.getCentreY();
        int bottom = top;
        juce::Path links;
        for (const auto row : placement.members)
        {
            if (!juce::isPositiveAndBelow(row, static_cast<int>(trackHeaders.size()))) continue;
            const auto& track = *trackHeaders[static_cast<size_t>(row)];
            if (!track.isVisible()) continue;
            const auto target = track.trackIconBounds().translated(origin.x + track.getX(), origin.y + track.getY());
            const int y = target.getCentreY();
            bottom = std::max(bottom, y);
            // Super Compact exposes the name anchor instead of a badge.
            const int end = target.getWidth() > 1 ? target.getX() : origin.x + track.getX();
            links.addRectangle(stem, y - line / 2, end - stem, line);
        }
        if (bottom <= top) continue;
        links.addRectangle(stem, top - line / 2, badge.getX() - stem, line);
        links.addRectangle(stem, top - line / 2, line, bottom - top + line);
        g.fillPath(links);
    }
}

void Editor::saveTrackSidebarWidth()
{
    if (!preferences.saveTrackSidebarWidth(preferredTrackSidebarWidth))
        setStatus("Could not save settings.");
}

void Editor::resized()
{
    auto area = getLocalBounds();
    const bool compact = getWidth() < 1150;
    constexpr int key = primaryBadgeSize, gap = leftPanelPadding;
    constexpr int utilityGap = 2, wideTransportWidth = 1500;
    const int utilitySize = getWidth() >= wideTransportWidth ? key : trackLaneBadgeSize;
    constexpr int statsWidth = 220, statsHeight = 12;
    constexpr int playbackWidth = 5 * key;
    constexpr int timingWidth = 3 * (gap + 2 * key);
    constexpr int clusterWidth = playbackWidth + gap + TransportClock::width + timingWidth;
    const bool narrow = getWidth() < narrowTransportWidth;
    const bool statsBelow = !narrow && appPreferences.showPerformanceStats;
    const bool showTimeBar = appPreferences.showTransportTimeBar;
    const int lowerRow = std::max(statsBelow ? statsHeight : 0, showTimeBar ? SongTimeBar::height : 0);
    const int utilityRowHeight = narrow ? key + gap : 0;
    // The single divider stroke belongs to the transport, outside its clear inset.
    const int transportHeight = 1 + 2 * gap + key + utilityRowHeight + (lowerRow ? gap + lowerRow : 0);
    const int volumeWidth = narrow ? 200 : 168;
    const auto transportRow = appPreferences.transportAtBottom ? area.removeFromBottom(transportHeight)
                                                               : area.removeFromTop(transportHeight);
    transportEdge = appPreferences.transportAtBottom ? transportRow.getY() : transportRow.getBottom();
    layoutIntegratedConsole(consoleWindow, area);
    auto toolbar = transportRow.reduced(gap, 0).withTrimmedTop(gap + (appPreferences.transportAtBottom ? 1 : 0))
                               .removeFromTop(key);
    auto transport = toolbar.withSizeKeepingCentre(clusterWidth, key).translated(0, utilityRowHeight);
    auto utilities = toolbar.withHeight(utilitySize);
    for (auto* button : { &saveButton, &mixerButton, &consoleButton, &museButton, &tunerButton, &autoLooperButton })
    {
        button->setBounds(utilities.removeFromLeft(utilitySize));
        utilities.removeFromLeft(button == &autoLooperButton ? gap : utilityGap);
    }
    projectSaveSpinner.setBounds(saveButton.getBounds().withSizeKeepingCentre(18, 18));
    for (auto* button : { &assistantButton, &followButton, &zoomIn, &zoomOut })
    {
        button->setBounds(utilities.removeFromRight(utilitySize));
        if (button != &zoomOut) utilities.removeFromRight(utilityGap);
    }
    if (!narrow)
        transport.setX(juce::jlimit(utilities.getX(), std::max(utilities.getX(), utilities.getRight() - volumeWidth - 2 * gap - clusterWidth),
                                    transport.getX()));
    clock.setDigital(appPreferences.digitalDisplay);
    if (outputFace.digital != appPreferences.digitalDisplay)
    {
        outputFace.digital = outputFaderLook.digital = appPreferences.digitalDisplay;
        outputFace.repaint();
        outputVolume.repaint();
    }
    const auto placeBank = [this, &transport](std::initializer_list<DeckButton*> buttons) {
        auto remaining = buttons.size();
        for (auto* button : buttons)
        {
            const int left = button == *buttons.begin() ? 0 : juce::Button::ConnectedOnLeft;
            const int right = --remaining == 0 ? 0 : juce::Button::ConnectedOnRight;
            if (button->deckStyle != appPreferences.deckButtons)
            {
                button->deckStyle = appPreferences.deckButtons;
                button->repaint();
            }
            button->setConnectedEdges(left | right);
            button->setBounds(transport.removeFromLeft(primaryBadgeSize));
        }
    };
    placeBank({&back, &forward, &stop, &play, &record});
    transport.removeFromLeft(gap);
    clock.setBounds(transport.removeFromLeft(TransportClock::width));
    songTimeBar.setVisible(showTimeBar);
    if (showTimeBar)
    {
        songTimeBar.setBounds(clock.getBounds().withY(clock.getBottom() + gap).withHeight(SongTimeBar::height));
        updateSongTime(session.position());
    }
    transport.removeFromLeft(gap);
    placeBank({&clickButton, &meterMenu});
    transport.removeFromLeft(gap);
    placeBank({&countInButton, &countInMenu});
    transport.removeFromLeft(gap);
    placeBank({&snapButton, &snapMenu});
    const int outputLeft = narrow ? utilities.getX() : snapMenu.getRight() + gap;
    const int outputRight = zoomOut.getX() - gap;
    const int availableOutputWidth = std::max(0, outputRight - outputLeft);
    const int faderWidth = std::min(volumeWidth, availableOutputWidth);
    const int volumeX = narrow ? outputRight - faderWidth : outputLeft;
    auto volume = juce::Rectangle<int>(volumeX, toolbar.getY(), faderWidth, key);
    performance.setVisible(appPreferences.showPerformanceStats);
    const auto statsBounds = narrow
        ? juce::Rectangle<int>(utilities.getX(), toolbar.getY(), statsWidth, key)
        : juce::Rectangle<int>(saveButton.getX(), toolbar.getBottom() + gap,
                               statsWidth, statsHeight);
    performance.setBounds(statsBounds);
    outputFace.setBounds(volume);
    volume.reduce(4, 2);
    auto details = volume.removeFromBottom(12);
    outputLevelLabel.setBounds(details.removeFromRight(29));
    details.removeFromRight(4);
    outputDeviceLabel.setBounds(details);
    updateOutputRouteCaption();
    outputSpeaker.setBounds(volume.removeFromLeft(18));
    outputVolume.setBounds(volume);

    if (songOverview.isVisible())
    {
        const auto height = (getHeight() >= 820 ? 40 : 32) + 2 * leftPanelPadding;
        const auto strip = appPreferences.transportAtBottom ? area.removeFromBottom(height) : area.removeFromTop(height);
        // Reserve the overview divider inside the strip, leaving the transport edge fixed.
        const auto inside = appPreferences.transportAtBottom ? strip.withTrimmedTop(1) : strip.withTrimmedBottom(1);
        songOverview.setBounds(inside.withTrimmedLeft(sidebar::selectionWidth + smallTrackFrameWidth).reduced(leftPanelPadding));
    }
    using NotificationPosition = AppPreferences::NotificationPosition;
    const auto position = appPreferences.notificationPosition;
    notificationArea = {};
    if (position != NotificationPosition::off)
    {
        // Anchor both notices over the workspace without consuming any of its layout area.
        const bool atTop = position == NotificationPosition::top ||
                           (position == NotificationPosition::transport && !appPreferences.transportAtBottom);
        const bool besideOverview = songOverview.isVisible() && atTop != appPreferences.transportAtBottom;
        const int edgePadding = besideOverview ? 0 : leftPanelPadding;
        auto overlay = area.reduced(leftPanelPadding, edgePadding);
        notificationArea = atTop ? overlay.removeFromTop(StatusToast::height)
                                 : overlay.removeFromBottom(StatusToast::height);
    }
    constexpr int minimumTimelineWidth = 215, minimumSidePanelWidth = 255;
    const auto utilityWidthBudget = std::max(0, area.getWidth() - AppPreferences::minimumTrackSidebarWidth - minimumTimelineWidth);
    auto* side = visibleSidePanel();
    if (arrangementNavigator.isVisible())
    {
        const auto available = std::max(0, utilityWidthBudget - (side ? minimumSidePanelWidth : 0));
        arrangementNavigator.setBounds(area.removeFromRight(std::min(compact ? 180 : 214, available)));
    }
    if (side)
    {
        const auto available = std::max(0, area.getWidth() - AppPreferences::minimumTrackSidebarWidth - minimumTimelineWidth);
        if (side == &assistant) assistantWidthLimit = available;
        side->setBounds(area.removeFromRight(std::min(side == &assistant ? assistantWidth : sidePanelWidth, available)));
    }
    assistantDivider.setVisible(side == &assistant);
    if (side == &assistant) assistantDivider.setBounds(assistant.getBounds().withWidth(AiChatDivider::width)
        .translated(-AiChatDivider::width / 2, 0));
    trackSidebarWidthLimit = juce::jlimit(AppPreferences::minimumTrackSidebarWidth, AppPreferences::maximumTrackSidebarWidth,
                                         area.getWidth() - minimumTimelineWidth);
    const auto trackWidth = std::min(preferredTrackSidebarWidth, trackSidebarWidthLimit);
    if (computerKeyboard.isVisible())
        computerKeyboard.setBounds(area.removeFromBottom(ComputerKeyboard::height));
    if (effectsRack.isVisible() && !effectsRack.docked())
    {
        effectsRack.setSmallTrackIcon(appPreferences.smallTrackIcons);
        effectsRack.setBounds(area.removeFromBottom(EffectsRack::height));
    }
    const auto pinned = !masterIsInline();
    const auto auxiliaryRulers = (overrideLane.isVisible() ? OverrideLane::height : 0) +
                                 (chordLane.isVisible() ? ChordLane::height : 0);
    const auto museMinimum = muse.isVisible() ? juce::roundToInt(std::min(area.getHeight(), MuseLane::minimumHeight) * museProgress) : 0;
    // A taller Muse must leave the Mixer enough room for its controls, like the device dock.
    const auto mixerReserve = mixerView.isVisible() ? juce::roundToInt(104.0 * mixerProgress) : 0;
    const auto sharedReserve = muse.isVisible() ? mixerReserve : 0;
    const auto masterBudget = std::max(0, area.getHeight() - tracksHeaderHeight - auxiliaryRulers - 92 - museMinimum - sharedReserve);
    const auto minimumMasterHeight = superCompactTrackHeight;
    masterOutput.setSmallTrackIcon(appPreferences.smallTrackIcons);
    const auto rawMasterHeight = animatedMasterHeight.value_or(masterHeight);
    auto shownMaster = std::max(minimumMasterHeight, rawMasterHeight);
    if (pinned && muse.isVisible())
        shownMaster = std::min(shownMaster, std::max(minimumMasterHeight, masterBudget));
    requestedMasterLanes = timeline.masterLaneHeights();
    timeline.shownMasterLanes = requestedMasterLanes;
    const auto requested = requestedMasterLanes[0] + requestedMasterLanes[1];
    if (pinned && (showMasterAnalysis || requested > 0))
    {
        const auto minimumAnalysis = showMasterAnalysis ? AnalysisPanelLayout::minimumHeight : 0;
        const auto laneBudget = std::max(0, masterBudget - minimumMasterHeight - minimumAnalysis);
        auto& heights = timeline.shownMasterLanes;
        if (requested > laneBudget)
        {
            const auto smaller = heights[0] <= heights[1] ? 0 : 1;
            heights[smaller] = std::min(heights[smaller], laneBudget / 2);
            heights[1 - smaller] = laneBudget - heights[smaller];
        }
        shownMaster = std::min(shownMaster, std::max(minimumMasterHeight,
            masterBudget - minimumAnalysis - heights[0] - heights[1]));
    }
    shownMasterAutomationHeight = timeline.shownMasterLanes[0] + timeline.shownMasterLanes[1];
    shownMasterHeight = shownMaster;
    timeline.setSmallTrackIcons(appPreferences.smallTrackIcons);
    const auto pinnedAnalysisBudget = std::max(0, masterBudget - shownMaster - shownMasterAutomationHeight);
    shownMasterAnalysisHeight = !showMasterAnalysis ? 0 : pinned ?
        std::min(masterAnalysisHeight, pinnedAnalysisBudget) : masterAnalysisHeight;
    const auto pinnedAnalysisHeight = pinned ? shownMasterAnalysisHeight + shownMasterAutomationHeight : 0;
    // In a short stack, reserve one Compact track instead of the usual 92 px
    // so the chord cards can still show their fret diagrams. Keep the extra
    // timeline space wherever the diagrams already fit.
    const auto panelBudget = area.getHeight() - shownMaster - pinnedAnalysisHeight - tracksHeaderHeight;
    const auto museBudget = panelBudget - auxiliaryRulers - 92 - sharedReserve;
    constexpr int diagramLaneHeight = 256;
    const auto extra = sharedReserve > 0 ? std::clamp(diagramLaneHeight - museBudget, 0, 92 - compactTrackHeight) : 0;
    const auto timelineReserve = 92 - juce::roundToInt(extra * museProgress);
    const auto museHeight = muse.isVisible() ? juce::roundToInt(museProgress * std::clamp(museBudget + extra,
        std::min(area.getHeight(), MuseLane::minimumHeight), std::min(area.getHeight(), muse.laneHeight()))) : 0;
    if (effectsRack.isVisible() && effectsRack.docked())
    {
        effectsRack.setSmallTrackIcon(appPreferences.smallTrackIcons);
        const auto reserve = shownMaster + pinnedAnalysisHeight + tracksHeaderHeight + auxiliaryRulers + museHeight + timelineReserve + mixerReserve;
        const auto budget = std::max(0, area.getHeight() - reserve);
        const auto height = budget >= EffectsRack::height ? std::min(budget, EffectsRack::preferredDockHeight)
                                                         : std::min(budget, EffectsRack::dockHeaderHeight);
        effectsRack.setBounds(area.removeFromBottom(height));
    }
    if (mixerView.isVisible())
    {
        const auto available = std::clamp(area.getHeight() - shownMaster - pinnedAnalysisHeight - tracksHeaderHeight - timelineReserve - museHeight, 0, MixerView::preferredHeight);
        const auto height = juce::roundToInt(available * mixerProgress);
        auto mixerLane = area.removeFromBottom(height);
        const auto titleWidth = juce::GlyphArrangement::getStringWidthInt(mixerTitle.getFont(), mixerTitle.getText()) + 2;
        const auto pane = mixerLane.removeFromLeft(trackWidth);
        mixerBackdrop.setBounds(pane);
        const bool smallIcons = appPreferences.smallTrackIcons;
        const auto layout = sidebar::mixer(pane, smallIcons, titleWidth);
        mixerClose.setBounds(layout.close);
        mixerReference.setBounds(layout.reference);
        mixerMix.setBounds(layout.mix);
        mixerBadge.setBounds(layout.badge);
        mixerTitle.setBounds(layout.title);
        masterVisualizer.setSmallTrackIcon(smallIcons);
        masterVisualizer.setBounds(layout.visualizer);
        mixerView.setBounds(mixerLane);
    }
    if (muse.isVisible())
    {
        muse.setSidebarLayout(trackWidth - sidebar::selectionWidth, appPreferences.smallTrackIcons);
        muse.setBounds(area.removeFromBottom(museHeight).withTrimmedLeft(sidebar::selectionWidth));
    }
    if (timelineScrollbar.isVisible())
        timelineScrollbar.setBounds(area.removeFromBottom(viewport.getScrollBarThickness()).withTrimmedLeft(trackWidth));
    timeline.setMasterRow(masterIsInline() ? masterBefore : juce::Uuid::null(), shownMaster + shownMasterAnalysisHeight + shownMasterAutomationHeight);
    if (showMasterAnalysis)
    {
        auto& lane = ensureAnalysisLane(juce::Uuid::null());
        auto& plotParent = masterIsInline() ? static_cast<juce::Component&>(timeline) : static_cast<juce::Component&>(*this);
        auto& headerParent = masterIsInline() ? static_cast<juce::Component&>(headers) : static_cast<juce::Component&>(*this);
        // Newly pinned components must stay behind the sidebar's resize target.
        if (lane.plot.getParentComponent() != &plotParent)
            plotParent.addAndMakeVisible(lane.plot, plotParent.getIndexOfChildComponent(&trackSidebarDivider));
        if (lane.header.getParentComponent() != &headerParent)
            headerParent.addAndMakeVisible(lane.header, headerParent.getIndexOfChildComponent(&trackSidebarDivider));
    }
    if (!masterIsInline())
    {
        if (masterHeader.getParentComponent() != this) addAndMakeVisible(masterHeader, getIndexOfChildComponent(&trackSidebarDivider));
        if (masterOutput.getParentComponent() != this) addAndMakeVisible(masterOutput, getIndexOfChildComponent(&trackSidebarDivider));
        area.removeFromBottom(shownMasterAutomationHeight);
        auto analysisArea = area.removeFromBottom(shownMasterAnalysisHeight);
        if (showMasterAnalysis)
        {
            auto& lane = *analysisLanes.at(juce::Uuid::null());
            lane.header.setBounds(analysisArea.removeFromLeft(trackWidth).withTrimmedLeft(sidebar::selectionWidth));
            lane.plot.setBounds(analysisArea);
        }
        auto masterLane = area.removeFromBottom(shownMaster);
        masterHeader.setBounds(masterLane.removeFromLeft(trackWidth).withTrimmedLeft(sidebar::selectionWidth));
        masterOutput.setBounds(masterLane);
    }
    else
    {
        if (masterHeader.getParentComponent() != &headers) headers.addAndMakeVisible(masterHeader);
        if (masterOutput.getParentComponent() != &timeline) timeline.addAndMakeVisible(masterOutput);
    }
    const auto rulerRow = area.removeFromTop(tracksHeaderHeight);
    bar.setBounds(rulerRow.withTrimmedLeft(trackWidth));
    // Measure from the painted divider, which extends one pixel into the sidebar.
    auto quickActions = rulerRow.withWidth(trackWidth).withTrimmedRight(smallTrackFrameWidth + quickActionInset);
    for (auto item = trackQuickActions.rbegin(); item != trackQuickActions.rend(); ++item)
    {
        item->setBounds(quickActions.removeFromRight(channelButtonSize).withSizeKeepingCentre(channelButtonSize, channelButtonSize));
        quickActions.removeFromRight(channelButtonGap);
    }
    if (overrideLane.isVisible())
        overrideLane.setBounds(area.removeFromTop(OverrideLane::height).withTrimmedLeft(trackWidth));
    if (chordLane.isVisible())
        chordLane.setBounds(area.removeFromTop(ChordLane::height).withTrimmedLeft(trackWidth));
    // The editor paints the left column outside the moving timeline components.
    // Inserting overrides above chords must also invalidate the old chord title.
    if (auxiliaryRulers > 0)
        repaint(0, rulerRow.getBottom(), trackWidth, auxiliaryRulers);
    arrangementOverlay.setBounds(getLocalBounds());
    layoutToast();
    exportProgress.setBounds(getLocalBounds().withSizeKeepingCentre(370, 72));
    projectLoading.setBounds(getLocalBounds().withSizeKeepingCentre(ProjectLoadingView::width, ProjectLoadingView::height));
    layoutPinnedTracks(area);
    headers.setBounds(area.removeFromLeft(trackWidth).withTrimmedLeft(sidebar::selectionWidth));
    viewport.setBounds(area);
    const auto hitWidth = std::min(TrackSidebarDivider::hitWidth, headers.getWidth());
    const auto dividerBottom = mixerView.isVisible() ? mixerView.getBottom() :
        muse.isVisible() ? muse.getBottom() : timelineAreaBottom();
    trackSidebarDivider.setBounds(viewport.getX() - hitWidth, bar.getY(), hitWidth + TrackSidebarDivider::timelineEdge,
                                std::max(0, dividerBottom - bar.getY()));
    fitTimeline();
}
}
