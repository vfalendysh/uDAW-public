#include "../../Editor/Editor.h"
#include "../../MergeTracksView.h"
#include "FindSettingsControl.h"

namespace studio::app
{
bool Editor::testArrangerTrackOrganization()
{
    TrackBadgePicker picker(TrackBadge::bassGuitar, "T", trackColour(0));
    auto chosen = TrackBadge::initial;
    picker.chosen = [&](TrackBadge badge) { chosen = badge; };
    std::vector<TrackBadgeButton*> badges;
    for (auto* child : picker.getChildren())
        if (auto* badge = dynamic_cast<TrackBadgeButton*>(child))
            badges.push_back(badge);
    if (badges.size() != 36 || badges[0]->getTitle() != "Track initial" ||
        badges[1]->getTitle() != "Acoustic Guitar" || badges[2]->getTitle() != "Electric Guitar" ||
        badges[3]->getTitle() != "Bass Guitar" || badges[24]->getTitle() != "Effects" ||
        badges[25]->getTitle() != "Loop" || badges[26]->getTitle() != "Performance" ||
        badges[35]->getTitle() != "MIDI" || !badges[3]->getToggleState())
        return false;
    const auto step = badges[1]->getX() - badges[0]->getX();
    if (step <= badges[0]->getWidth()) return false;
    for (size_t i = 0; i < badges.size(); ++i)
        if (badges[i]->getBounds() != badges[0]->getBounds().translated(
                static_cast<int>(i % 6) * step, static_cast<int>(i / 6) * step) ||
            !picker.getLocalBounds().contains(badges[i]->getBounds()))
            return false;
    constexpr std::array<std::pair<size_t, TrackBadge>, 4> checks {{
        {3, TrackBadge::bassGuitar}, {25, TrackBadge::loop}, {26, TrackBadge::performance}, {35, TrackBadge::midi}
    }};
    for (const auto [index, badge] : checks)
    {
        badges[index]->onClick();
        if (chosen != badge) return false;
    }
    const auto capture = juce::SystemStats::getEnvironmentVariable("UDAW_TRACK_ICONS_SCREENSHOT", {});
    if (juce::File::isAbsolutePath(capture))
    {
        const juce::File destination(capture);
        if (destination.getParentDirectory().createDirectory().failed()) return false;
        auto output = destination.createOutputStream();
        if (!output || !output->setPosition(0) || output->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(picker.createComponentSnapshot(picker.getLocalBounds()), *output))
            return false;
    }

    const bool narrow = getWidth() < narrowTransportWidth;
    if (!(back.getX() < forward.getX() && forward.getX() < stop.getX() &&
          stop.getX() < play.getX() && play.getX() < record.getX() && record.getRight() < clock.getX() &&
          clock.getRight() < clickButton.getX() && clickButton.getRight() == meterMenu.getX() &&
          meterMenu.getRight() + leftPanelPadding == countInButton.getX() && countInButton.getRight() == countInMenu.getX() &&
          countInMenu.getRight() + leftPanelPadding == snapButton.getX() && snapButton.getRight() == snapMenu.getX() &&
          (narrow || snapMenu.getRight() < outputVolume.getX()) && outputVolume.getRight() < zoomOut.getX() &&
          outputDeviceLabel.getY() == outputVolume.getBottom() &&
          zoomOut.getRight() < zoomIn.getX() && zoomIn.getRight() < followButton.getX()) ||
        saveButton.getRight() + 2 != mixerButton.getX() || mixerButton.getRight() + 2 != consoleButton.getX() ||
        consoleButton.getRight() + 2 != museButton.getX() ||
        museButton.getRight() + 2 != tunerButton.getX() ||
        tunerButton.getRight() + 2 != autoLooperButton.getX() || (!narrow && autoLooperButton.getRight() >= back.getX()) ||
        !tunerButton.isVisible() || !autoLooperButton.isVisible() ||
        followButton.getRight() + 2 != assistantButton.getX() ||
        back.getY() - outputFace.getY() != (narrow ? outputFace.getHeight() + leftPanelPadding : 0) ||
        mixerButton.getY() != saveButton.getY() ||
        outputFace.getY() - (appPreferences.transportAtBottom ? transportEdge + 1 : 0) != leftPanelPadding ||
        (appPreferences.transportAtBottom ? getHeight() : transportEdge - 1) -
            std::max(songTimeBar.isVisible() ? songTimeBar.getBottom() : back.getBottom(),
                     performance.isVisible() ? performance.getBottom() : 0) != leftPanelPadding ||
        countInMenu.getY() != back.getY() || followButton.getY() != saveButton.getY() ||
        !countInButton.getToggleState() || countInBars != 1 ||
        assistantButton.getRight() != getWidth() - leftPanelPadding ||
        TransportClock::barsAt(0, 120) != "001.1" || TransportClock::barsAt(1.5, 120) != "001.4" ||
        TransportClock::barsAt(2, 120) != "002.1" || TransportClock::barsAt(1.6, 150) != "002.1" ||
        TransportClock::barsAt(1.5, 120, {3, 4}) != "002.1" || TransportClock::barsAt(1.25, 120, {6, 8}) != "001.6" ||
        TransportClock::timeAt(59.999) != "00:59.99" || TransportClock::timeAt(60) != "01:00.00")
        return false;
    const int expectedSideSize = getWidth() >= 1500 ? 36 : 24;
    for (const auto* button : {&saveButton, &mixerButton, &consoleButton, &museButton, &tunerButton, &autoLooperButton,
                               &zoomOut, &zoomIn, &followButton, &assistantButton})
        if (button->getWidth() != expectedSideSize || button->getHeight() != expectedSideSize ||
            button->getY() != outputFace.getY())
            return false;
    auto* tempoUp = dynamic_cast<juce::Button*>(clock.getComponentAt(clock.getWidth() - 19, 8));
    auto* tempoDown = dynamic_cast<juce::Button*>(clock.getComponentAt(clock.getWidth() - 19, 24));
    if (!tempoUp || !tempoDown || !tempoUp->onClick || !tempoDown->onClick)
        return false;
    const auto beforeTempo = session.arrangement().bpm;
    tempoUp->onClick();
    if (session.arrangement().bpm != beforeTempo + 1)
        return false;
    tempoDown->onClick();
    if (session.arrangement().bpm != beforeTempo)
        return false;
    session.setTimeSignature({3, 8});
    updateControls();
    forward.onClick();
    if (std::abs(session.position() - 0.75) > 1.0e-6)
        return false;
    back.onClick();
    if (session.position() != 0)
        return false;
    BarRuler ruler;
    ruler.setSize(400, 34);
    ruler.markers = {{"Verse", 1.0, std::nullopt}};
    ruler.snapDivision = 4;
    ruler.markerRevision = 81;
    double movedMarker = -1;
    ruler.markerMoved = [&](int index, double time, uint64_t revision) {
        if (index == 0 && revision == 81) movedMarker = time;
    };
    const auto eventTime = juce::Time::getCurrentTime();
    const juce::Point<float> flag(101, 28), destination(138, 28);
    const auto eventAt = [&](juce::Point<float> point, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &ruler, &ruler, eventTime, flag, eventTime, 1, dragged);
    };
    ruler.mouseDown(eventAt(flag, false));
    ruler.mouseDrag(eventAt(destination, true));
    ruler.mouseUp(eventAt(destination, true));
    if (movedMarker != 1.5)
        return false;
    session.setTimeSignature({4, 4});
    for (int i = 0; i < 5; ++i)
        session.addTrack();
    const auto project = session.arrangement();
    ProjectView legacyView;
    legacyView.usesCompactTrackLayout = true;
    legacyView.trackHeights = {50, 127, 153};
    legacyView.expandedHeight = 127;
    legacyView.automationRows.emplace_back(project.tracks.front().id.toString(), static_cast<int>(AutomationParameter::tone));
    timeline.restoreRows(project, legacyView);
    if (timeline.trackHeight(0) != collapsedTrackHeight || timeline.trackHeight(1) != defaultExpandedTrackHeight ||
        timeline.trackHeight(2) != 153 || timeline.expandedHeight != defaultExpandedTrackHeight ||
        !timeline.showsAutomation(0, AutomationParameter::tone))
        return false;
    const ProjectView compactView {.trackHeights = {compactTrackHeight, collapsedTrackHeight, defaultExpandedTrackHeight,
                                                   superCompactTrackHeight}};
    timeline.restoreRows(project, compactView);
    if (timeline.trackHeight(0) != compactTrackHeight || timeline.trackHeight(1) != collapsedTrackHeight ||
        timeline.trackHeight(2) != defaultExpandedTrackHeight || timeline.trackHeight(3) != superCompactTrackHeight)
        return false;
    timeline.restoreRows(project, {});
    updateControls();
    const auto clickHeader = [&](int index, int modifiers) {
        auto& header = *trackHeaders[static_cast<size_t>(index)];
        const auto point = header.getLocalBounds().getCentre().toFloat();
        const auto now = juce::Time::getCurrentTime();
        header.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys(modifiers),
                                         0, 0, 0, 0, 0, &header, &header, now, point, now, 1, false));
    };
    const std::vector range {project.tracks[0].id, project.tracks[1].id, project.tracks[2].id};
    clickHeader(0, juce::ModifierKeys::leftButtonModifier);
    clickHeader(2, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    if (timeline.trackSelection() != range) return false;
    clickHeader(3, juce::ModifierKeys::leftButtonModifier);
    auto& marqueeHeader = *trackHeaders.front();
    const auto press = marqueeHeader.getLocalBounds().getCentre().toFloat();
    const auto finish = press.translated(20.0f, static_cast<float>(trackHeaders[2]->getY() - marqueeHeader.getY()));
    const auto marqueeEvent = [&](juce::Point<float> point, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier,
            0, 0, 0, 0, 0, &marqueeHeader, &marqueeHeader, eventTime, press, eventTime, 1, dragged);
    };
    marqueeHeader.mouseDown(marqueeEvent(press, false));
    marqueeHeader.mouseDrag(marqueeEvent(finish, true));
    if (!trackMarquee || timeline.trackSelection() != range) return false;
    marqueeHeader.mouseUp(marqueeEvent(finish, true));
    if (trackMarquee) return false;
    clickHeader(1, juce::ModifierKeys::rightButtonModifier);
    if (!juce::PopupMenu::dismissAllActiveMenus() || timeline.trackSelection() != range) return false;
    DawMenu backgroundMenu{appPreferences.keyBindings};
    addProjectTrackActions(backgroundMenu, true, false);
    bool hasFolder = false, hasMerge = false;
    for (juce::PopupMenu::MenuItemIterator item(backgroundMenu); item.next();)
    {
        hasFolder |= item.getItem().itemID == trackCreateFolder && item.getItem().isEnabled;
        hasMerge |= item.getItem().itemID == trackMerge && item.getItem().isEnabled;
    }
    if (!hasFolder || !hasMerge) return false;
    runCommand(trackMerge);
    auto* mergeDialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    auto* mergeForm = mergeDialog ? dynamic_cast<MergeTracksView*>(mergeDialog->getContentComponent()) : nullptr;
    if (!mergeForm) return false;
    auto* mergeButton = findSettingsControl<juce::TextButton>(*mergeForm, "Apply");
    auto mergeReady = mergeButton && mergeButton->isEnabled();
    for (size_t i = 0; mergeReady && i < project.tracks.size(); ++i)
    {
        const auto title = juce::String(i + 1) + ". " + project.tracks[i].name;
        const auto* choice = findSettingsControl<juce::ToggleButton>(*mergeForm, title);
        mergeReady = choice && choice->getToggleState() == (i < range.size());
    }
    mergeDialog->closeButtonPressed();
    if (!mergeReady) return false;
    clickHeader(1, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier);
    if (timeline.trackSelection() != std::vector{project.tracks[0].id, project.tracks[2].id}) return false;
    clickHeader(2, juce::ModifierKeys::leftButtonModifier);
    if (timeline.trackSelection() != std::vector{project.tracks[2].id}) return false;
    runCommand(trackHide);
    if (!timeline.trackHidden(2) || trackHeaders[2]->isVisible() || !trackQuickActions[showRowsAction].isEnabled()) return false;
    trackQuickActions[showRowsAction].onClick();
    if (timeline.trackHidden(2) || !trackHeaders[2]->isVisible() || trackQuickActions[showRowsAction].isEnabled()) return false;
    const auto arrangementRevision = session.revision();
    const auto useFolderButton = [&](bool create) {
        auto& button = trackQuickActions[newFolderAction];
        if (!button.isEnabled() || !button.onClick || button.getTitle() != tr("New track folder") ||
            getComponentAt(button.getBounds().getCentre()) != &button) return false;
        button.onClick();
        auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
        if (!dialog) return false;
        auto* field = findSettingsControl<juce::TextEditor>(*dialog, tr("Folder name"));
        auto* action = findSettingsControl<juce::TextButton>(*dialog, tr(create ? "Apply" : "Cancel"));
        if (!field || !action || !action->onClick) { dialog->closeButtonPressed(); return false; }
        field->setText("Rhythm", false);
        action->onClick();
        return true;
    };
    if (!enabledCommand(trackCreateFolder) || !useFolderButton(false) || !timeline.folders().empty() ||
        !useFolderButton(true) || timeline.folders().empty() || timeline.folders().front().name != "Rhythm" ||
        timeline.folders().size() != 1 || !timeline.folders().front().members.empty() ||
        timeline.folderLayout().size() != 1 || timeline.trackAt(0) != -1 || folderHeaders.empty() ||
        !folderHeaders[0]->isVisible() || folderHeaders[0]->badgeBounds().getX() != laneFrameInset ||
        folderHeaders[0]->badgeBounds().getY() - 1 != leftPanelPadding ||
        folderHeaders[0]->getHeight() - folderHeaders[0]->badgeBounds().getBottom() - 1 != leftPanelPadding) return false;
    const auto folder = timeline.folders().front().id;
    const auto firstTrack = project.tracks[0].id;
    const auto lastTrack = project.tracks[2].id;
    togglePinnedTracks({firstTrack, lastTrack});
    if (!pinnedOverview.isVisible() || pinnedOverview.getHeight() != 2 * pinnedTrackRowHeight() ||
        pinnedOverview.getBottom() != viewport.getY() ||
        decodeProjectView(encodeProjectView(projectView())).pinnedTracks.size() != 2) return false;
    const auto pinnedEdges = pinnedOverview.createComponentSnapshot({0, 0, 12, pinnedOverview.getHeight()});
    for (int y = pinnedTrackRowHeight() / 2; y < pinnedEdges.getHeight(); y += pinnedTrackRowHeight())
        for (int x = 7; x < 10; ++x)
            if (pinnedEdges.getPixelAt(x, y) != pinnedEdges.getPixelAt(11, y)) return false;
    const auto pinnedBounds = pinnedOverview.getBounds();
    const auto previousScroll = viewport.getViewPosition();
    auto& firstHeader = *trackHeaders.front();
    auto* grip = findSettingsControl<TrackResizeGrip>(firstHeader);
    if (!grip || !grip->isVisible()) return false;
    const auto gripCentre = grip->getLocalBounds().getCentre();
    const auto scrollY = viewport.getViewedComponent()->getLocalPoint(grip, gripCentre).y + 1;
    std::vector<int> openingHeights;
    if (scrollY > viewport.getViewedComponent()->getHeight() - viewport.getViewHeight())
    {
        for (int i = 0; i < timeline.trackCount(); ++i) openingHeights.push_back(timeline.trackHeight(i));
        auto taller = openingHeights;
        std::fill(taller.begin() + 1, taller.end(), maximumTrackHeight);
        timeline.setRowHeights(taller);
        fitTimeline();
    }
    viewport.setViewPosition(previousScroll.x, scrollY);
    const auto hidden = getLocalPoint(grip, gripCentre);
    const auto visible = hidden.withY(viewport.getY());
    if (viewport.getViewPositionY() != scrollY || pinnedOverview.getBounds() != pinnedBounds ||
        hidden.y != pinnedBounds.getBottom() - 1 || getComponentAt(hidden) != &pinnedOverview ||
        getComponentAt(visible) != grip)
        return false;
    if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_PINNED_TRACKS_SCREENSHOT", {});
        juce::File::isAbsolutePath(path))
    {
        auto image = juce::File(path).createOutputStream();
        if (!image || !image->setPosition(0) || image->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(getLocalBounds()), *image)) return false;
    }
    if (!openingHeights.empty())
    {
        timeline.setRowHeights(openingHeights);
        fitTimeline();
    }
    togglePinnedTracks({firstTrack, lastTrack});
    if (pinnedOverview.isVisible() || !projectView().pinnedTracks.empty()) return false;
    viewport.setViewPosition(previousScroll);
    const auto captureFolder = [&](const char* file) {
        const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_TRACK_FOLDER_SCREENSHOT", {});
        if (!juce::File::isAbsolutePath(path)) return true;
        auto output = juce::File(path).getSiblingFile(file).createOutputStream();
        auto bounds = laneDropArea().withLeft(0).withTop(bar.getY());
        bounds.setHeight(std::min(452, bounds.getHeight()));
        bounds.setWidth(std::min(headers.getRight() + 200, bounds.getWidth()));
        return output && output->setPosition(0) && output->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(bounds), *output);
    };
    const auto dragIntoFolder = [&](int row) {
        auto& track = *trackHeaders[static_cast<size_t>(row)];
        viewport.setViewPosition(viewport.getViewPositionX(), 0);
        const auto start = juce::Point<float>{12.f, 12.f};
        const auto target = track.getLocalPoint(folderHeaders.front().get(), folderHeaders.front()->getLocalBounds().getCentre()).toFloat();
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&](auto point, bool dragged) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
                juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &track, &track, now, start, now, 1, dragged);
        };
        track.mouseDown(event(start, false));
        track.mouseDrag(event(target, true));
        const auto highlighted = trackLaneDrag && trackLaneDrag->drop && trackLaneDrag->drop->folder == folder &&
            trackLaneDrag->preview.isValid() && captureFolder("drag-into-folder.png");
        track.mouseUp(event(target, true));
        return highlighted && !trackLaneDrag && timeline.folders().front().contains(project.tracks[static_cast<size_t>(row)].id);
    };
    if (!dragIntoFolder(0) || !dragIntoFolder(2) ||
        timeline.folderLayout().size() != 1 || !(timeline.trackTop(0) < timeline.trackTop(2) &&
            timeline.trackTop(2) < timeline.trackTop(1)) || timeline.trackAt(timeline.trackTop(2)) != 2) return false;
    viewport.setViewPosition(viewport.getViewPositionX(), 0);
    const auto& folderHeader = *folderHeaders.front();
    const auto folderCentre = folderHeader.getY() + folderHeader.badgeBounds().getCentreY();
    constexpr int stemX = 6; // One frame pixel and five clear pixels before the 2 px stem.
    const auto linkColour = secondary.interpolatedWith(accent, 0.45f);
    const auto memberCentre = [&](int row) {
        const auto& header = *trackHeaders[static_cast<size_t>(row)];
        return header.getY() + header.trackIconBounds().getCentreY();
    };
    const auto checkTree = [&] {
        const int indent = folderHeader.badgeBounds().getX();
        if (indent - 1 != 12 || trackHeaders[0]->getX() != indent || trackHeaders[2]->getX() != indent ||
            trackHeaders[1]->getX() != 0) return false;
        const auto image = createComponentSnapshot(headers.getBounds().withWidth(2 * indent + 1));
        const auto linked = [&](int x, int y) { return image.getPixelAt(x, y) == linkColour; };
        for (int y = folderCentre - 1; y <= memberCentre(2); ++y)
            if (!linked(stemX, y) || !linked(stemX + 1, y) || linked(stemX - 1, y)) return false;
        if (image.getPixelAt(0, memberCentre(0)) != grid || image.getPixelAt(indent, memberCentre(0) + 4) != grid ||
            linked(stemX + 2, folderCentre + 4) || linked(stemX, memberCentre(2) + 1) ||
            linked(stemX, memberCentre(1))) return false;
        const auto branch = [&](int y, int end) {
            for (int x = stemX + 2; x < end; ++x)
                if (!linked(x, y - 1) || !linked(x, y) || linked(x, y - 2) || linked(x, y + 1)) return false;
            return !linked(end, y);
        };
        return branch(folderCentre, indent) && branch(memberCentre(0), indent + trackHeaders[0]->trackIconBounds().getX()) &&
               branch(memberCentre(2), indent + trackHeaders[2]->trackIconBounds().getX());
    };
    clickHeader(0, juce::ModifierKeys::leftButtonModifier);
    clickHeader(2, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    if (timeline.trackSelection() != std::vector{firstTrack, lastTrack}) return false;
    const auto alignedControls = [&] {
        auto& member = *trackHeaders[0];
        auto& other = *trackHeaders[1];
        const auto badge = member.trackIconBounds();
        const auto* a = findSlider(member, "Gain");
        const auto* b = findSlider(other, "Gain");
        for (auto* child : member.getChildren())
            if (const auto* label = dynamic_cast<juce::Label*>(child);
                label && label->getText() == "Gain" && label->getBounds().intersects(badge)) return false;
        return a && b && member.getX() + a->getX() == other.getX() + b->getX() && a->getWidth() == b->getWidth();
    };
    if (!alignedControls() || !captureFolder("folder-large.png") || !checkTree()) return false;
    {
        runCommand(viewSmallTrackIcons);
        const juce::ScopeGuard resetIcons{[&] { runCommand(viewSmallTrackIcons); }};
        if (!alignedControls() || !captureFolder("folder-small.png") || !checkTree()) return false;
    }
    toggleTrackFolder(folder);
    if (!timeline.trackHidden(0) || timeline.trackHidden(1) || !timeline.trackHidden(2) || trackHeaders[2]->isVisible() ||
        timeline.trackTop(1) != TrackFolderButton::rowHeight || session.revision() != arrangementRevision ||
        createComponentSnapshot(headers.getBounds().withWidth(stemX + 1)).getPixelAt(stemX, folderCentre) == linkColour)
        return false;
    runCommand(viewArrangementNavigator);
    if (!checkedCommand(viewArrangementNavigator) || viewport.getRight() > arrangementNavigator.getX()) return false;
    arrangementNavigator.select(2);
    if (timeline.selectedTrack != 2 || timeline.trackHidden(0) || timeline.trackHidden(2) || !trackHeaders[2]->isVisible())
        return false;
    const auto priorPosition = session.position();
    arrangementNavigator.jump(0.5);
    if (std::abs(session.position() - 0.5) > 1e-4) return false;
    session.seek(priorPosition);
    runCommand(viewArrangementNavigator);
    if (!moveTrackToFolder(firstTrack, std::nullopt, "Guitar") || !moveTrackToFolder(lastTrack, std::nullopt) ||
        timeline.folders().size() != 2 || !timeline.folders().front().members.empty() ||
        timeline.folderAt(2) || !timeline.folders().back().contains(firstTrack)) return false;
    runCommand(viewCompactTracks);
    if (folderHeaders.front()->getHeight() != TrackFolderButton::heightFor(TrackFolder::Size::compact) ||
        timeline.folderLayout().front().height != folderHeaders.front()->getHeight()) return false;
    runCommand(viewSuperCompactTracks);
    if (folderHeaders.front()->getHeight() != superCompactTrackHeight ||
        decodeProjectView(encodeProjectView(projectView(false))).trackFolders.front().size != TrackFolder::Size::superCompact)
        return false;
    {
        runCommand(viewSmallTrackIcons);
        const juce::ScopeGuard restoreIcons{[&] { runCommand(viewSmallTrackIcons); }};
        trackQuickActions[largerAction].onClick();
        if (timeline.folders().front().size != TrackFolder::Size::compact ||
            timeline.targetTrackHeight(0) != compactTrackHeight || masterHeight != compactTrackHeight) return false;
        trackQuickActions[smallerAction].onClick();
        const auto expectedBadge = juce::Rectangle<int>{13, 6, 24, 24};
        if (!checkedCommand(viewSmallTrackIcons) || !checkedCommand(viewSuperCompactTracks) ||
            !masterHeader.hasSuperCompactLayout() ||
            timeline.targetTrackHeight(0) != superCompactTrackHeight ||
            timeline.trackHeight(0) != superCompactTrackHeight ||
            std::any_of(trackHeaders.begin(), trackHeaders.end(), [](const auto& header) {
                return header->isVisible() && !header->hasSuperCompactLayout();
            }) ||
            std::any_of(folderHeaders.begin(), folderHeaders.end(), [&](const auto& header) {
                return header->isVisible() && (header->getHeight() != trackLaneHeadingHeight ||
                                              header->badgeBounds().translated(header->getX(), 0) != expectedBadge);
            })) return false;
        viewport.setViewPosition(0, 0);
        const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_TRACK_FOLDER_SCREENSHOT", {});
        if (juce::File::isAbsolutePath(path))
        {
            const auto bounds = headers.getBounds().withHeight(std::min(headers.getHeight(), timeline.trackTop(3)));
            auto stream = juce::File(path).createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(createComponentSnapshot(bounds), *stream)) return false;
        }
    }
    runCommand(viewOptimalTrackHeights);
    if (folderHeaders.front()->getHeight() != TrackFolderButton::rowHeight) return false;
    const auto remainingFolder = timeline.folders().back().id;
    const auto beforeFolderMove = session.revision();
    moveTopLevelLane(lastTrack, false, remainingFolder);
    const auto moved = trackIndex(lastTrack);
    const auto placement = std::find_if(timeline.folderLayout().begin(), timeline.folderLayout().end(), [&](const auto& placed) {
        return timeline.folders()[placed.index].id == remainingFolder;
    });
    if (placement == timeline.folderLayout().end() || timeline.trackTop(moved) >= placement->y || timeline.folderAt(moved))
    {
        std::fputs("Dropping a track before a folder did not position it at the root.\n", stderr);
        return false;
    }
    moveTopLevelLane(remainingFolder, true, juce::Uuid::null());
    const auto savedFolders = decodeProjectView(encodeProjectView(projectView(false))).trackFolders;
    if (savedFolders.back().beforeTrack != juce::Uuid::null() || savedFolders.back().id != remainingFolder)
    {
        std::fputs("The moved folder did not round-trip in its new position.\n", stderr);
        return false;
    }
    const auto foldersBeforeRemoval = timeline.folders();
    removeTrackFolder(remainingFolder);
    if (timeline.folders().size() + 1 != foldersBeforeRemoval.size()) return false;
    runCommand(editUndo);
    if (timeline.folders() != foldersBeforeRemoval) return false;
    runCommand(editRedo);
    if (timeline.folders().size() + 1 != foldersBeforeRemoval.size()) return false;
    runCommand(editUndo);
    applyTrackFolders({});
    if (session.revision() != beforeFolderMove)
    {
        if (!session.undo()) return false;
        midiEdited();
    }
    {
        const auto selection = std::vector{project.tracks[0].id, project.tracks[2].id};
        constexpr auto ctrl = juce::ModifierKeys::ctrlModifier;
        constexpr auto shift = juce::ModifierKeys::shiftModifier;
        runCommand(trackSelectAll);
        if (timeline.trackSelection().size() != project.tracks.size()) return false;
        timeline.selectTracks(selection);
        if (!keyPressed(juce::KeyPress('C', ctrl, 0)) || trackClipboard.content.tracks.size() != 2) return false;
        selectTrack(1);
        if (!keyPressed(juce::KeyPress('V', ctrl | shift, 0)) || timeline.trackSelection().size() != 2 ||
            session.arrangement().tracks.size() != project.tracks.size() + 2 ||
            session.arrangement().tracks[3].id != project.tracks[1].id)
            return false;
        runCommand(editUndo);
        if (session.arrangement().tracks.size() != project.tracks.size()) return false;
        selectTrack(0);
        if (const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_PASTE_TRACK_SCREENSHOT", {});
            juce::File::isAbsolutePath(path))
        {
            headers.menuRequested();
            auto* popup = juce::Component::getCurrentlyModalComponent();
            auto output = juce::File(path).createOutputStream();
            const auto captured = popup && output && output->setPosition(0) && output->truncate().wasOk() &&
                juce::PNGImageFormat().writeImageToStream(popup->createComponentSnapshot(popup->getLocalBounds()), *output);
            juce::PopupMenu::dismissAllActiveMenus();
            if (!captured) return false;
        }
        pasteTrackSelection(TrackPastePosition::end);
        const auto appended = session.arrangement().tracks;
        if (appended.size() != project.tracks.size() + 2 ||
            !std::equal(project.tracks.begin(), project.tracks.end(), appended.begin(),
                        [](const auto& existing, const auto& current) { return existing.id == current.id; }) ||
            timeline.trackSelection() != std::vector{appended[appended.size() - 2].id, appended.back().id}) return false;
        runCommand(editUndo);
        if (session.arrangement().tracks.size() != project.tracks.size()) return false;
        timeline.selectTracks(selection);
        if (!keyPressed(juce::KeyPress('X', ctrl, 0)) ||
            session.arrangement().tracks.size() != project.tracks.size() - 2 || trackClipboard.content.tracks.size() != 2)
            return false;
        runCommand(editUndo);
        if (session.arrangement().tracks.size() != project.tracks.size()) return false;
        trackClipboard = {};
    }

    return testArrangerAutomationMixer(project, eventTime);
}
}
