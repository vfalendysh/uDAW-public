#include "Editor.h"

namespace studio::app
{
int Editor::trackHeaderIndent(int row) const
{
    // The member frame begins at the folder badge's left edge.
    return timeline.folderAt(row) ? laneFrameInset : 0;
}

void Editor::layoutHeaders()
{
    if (masterHeader.getParentComponent() == &headers)
        masterHeader.setBounds(0, timeline.masterRowTop() - viewport.getViewPositionY(), headers.getWidth(), shownMasterHeight);
    const auto pianoRow = timeline.pianoRollRow();
    size_t nextFolder = 0;
    for (const auto& placement : timeline.folderLayout())
    {
        if (nextFolder == folderHeaders.size())
        {
            auto button = std::make_unique<TrackFolderButton>();
            button->onClick = [this, header = button.get()] { toggleTrackFolder(header->folderId); };
            button->openMenu = [this, header = button.get()] { showTrackFolderMenu(header->folderId); };
            button->reorder = [this, header = button.get()](const auto& event, bool finished) {
                dragFolderLane(header->folderId, event, finished);
            };
            headers.addAndMakeVisible(*button);
            folderHeaders.push_back(std::move(button));
        }
        auto& button = *folderHeaders[nextFolder++];
        const auto& folder = timeline.folders()[placement.index];
        button.folderId = folder.id;
        button.setSmallTrackIcon(appPreferences.smallTrackIcons);
        button.setVisible(true);
        button.setBounds(0, placement.y - viewport.getViewPositionY(), headers.getWidth(), placement.height);
        button.setFolderName(folder.name);
        const auto hasTracks = folderHasTracks(folder);
        button.setToggleState(hasTracks && !folder.collapsed, juce::dontSendNotification);
        button.setTooltip(hasTracks ? folder.name + "\n" +
            tr(folder.collapsed ? "Expand track folder" : "Collapse track folder") : folder.name);
    }
    for (size_t i = nextFolder; i < folderHeaders.size(); ++i)
        folderHeaders[i]->setVisible(false);
    int index = 0;
    for (const auto& track : trackHeaders)
    {
        if (index < timeline.trackCount())
        {
            track->setChildLaneAttachment(guitarTabsVisible(index) || musicScoreVisible(index) || index == pianoRow || !timeline.autoScoreBounds(index).isEmpty() ||
                                          !timeline.analysisBounds(index).isEmpty() ||
                                          timeline.automationVisibility(index) != 0 || timeline.hasPluginLanes(index) || timeline.showsTakes(index));
            track->setVisible(!timeline.trackHidden(index));
            const auto indent = trackHeaderIndent(index);
            track->setFolderIndent(indent);
            track->setBounds(indent, timeline.trackTop(index) - viewport.getViewPositionY(),
                             headers.getWidth() - indent, timeline.trackHeight(index));
        }
        ++index;
    }
    const auto layoutChild = [this](auto& header, int row, juce::Rectangle<int> bounds) {
        const auto valid = !bounds.isEmpty() && juce::isPositiveAndBelow(row, trackHeaders.size());
        header.setVisible(valid);
        if (!valid) return;
        header.setSmallTrackIcon(appPreferences.smallTrackIcons);
        header.setControlStart(trackHeaders[static_cast<size_t>(row)]->automationControlStart());
        if constexpr (std::is_same_v<std::decay_t<decltype(header)>, AutomationLaneHeader>)
            header.setContinues(bounds.getBottom() < timeline.trackFamilyBounds(row).getBottom());
        const auto indent = trackHeaderIndent(row);
        header.setBounds(indent, bounds.getY() - viewport.getViewPositionY(), headers.getWidth() - indent, bounds.getHeight());
    };
    for (const auto& [lane, header] : automationHeaders)
    {
        if (lane.first.isNull()) continue;
        const auto row = trackIndex(lane.first);
        layoutChild(*header, row, timeline.automationBounds(row, lane.second));
    }
    for (const auto& [key, header] : pluginLaneHeaders)
    {
        const auto row = trackIndex(key.track);
        layoutChild(*header, row, timeline.pluginLaneBounds(row, key.insert, key.parameter, key.slot));
    }
    layoutGuitarTabs();
    for (const auto& [id, header] : autoScoreHeaders)
    {
        const auto row = trackIndex(id);
        const auto bounds = timeline.autoScoreBounds(row);
        header->setVisible(!bounds.isEmpty());
        if (!bounds.isEmpty())
        {
            const auto indent = trackHeaderIndent(row);
            header->setSmallTrackIcon(appPreferences.smallTrackIcons);
            header->setContinues(bounds.getBottom() < timeline.trackFamilyBounds(row).getBottom());
            header->setBounds(indent, bounds.getY() - viewport.getViewPositionY(), headers.getWidth() - indent, bounds.getHeight());
        }
    }
    for (const auto& [lane, header] : takeHeaders)
    {
        const auto row = trackIndex(lane.first);
        layoutChild(*header, row, timeline.takeLaneBounds(row, lane.second));
    }
    std::erase_if(analysisLanes, [this](const auto& entry) {
        return entry.first.isNull() ? !showMasterAnalysis : !timeline.shownAnalysis().contains(entry.first) || trackIndex(entry.first) < 0;
    });
    const auto viewX = viewport.getViewPositionX(), viewY = viewport.getViewPositionY();
    for (const auto& id : timeline.shownAnalysis())
    {
        const auto row = trackIndex(id);
        const auto bounds = timeline.analysisBounds(row);
        if (bounds.isEmpty() && !analysisLanes.contains(id)) continue;
        auto& lane = ensureAnalysisLane(id);
        lane.plot.setVisible(!bounds.isEmpty());
        lane.header.setVisible(!bounds.isEmpty());
        if (bounds.isEmpty()) continue;
        const auto indent = trackHeaderIndent(row);
        lane.header.setSmallTrackIcon(appPreferences.smallTrackIcons);
        lane.header.setBounds(indent, bounds.getY() - viewY, headers.getWidth() - indent, bounds.getHeight());
        lane.header.update(analysisMask(id), trackHeaders[static_cast<size_t>(row)]->childLaneTint(),
                           pausedAnalysis.contains(id));
        lane.plot.setBounds(bounds.withX(viewX).withWidth(viewport.getViewWidth()));
    }
    if (showMasterAnalysis)
    {
        auto& lane = ensureAnalysisLane(juce::Uuid::null());
        const auto bounds = masterHeader.getBounds();
        lane.header.setSmallTrackIcon(appPreferences.smallTrackIcons);
        lane.header.setPinned(!masterIsInline());
        lane.header.setBounds(bounds.translated(0, bounds.getHeight()).withHeight(shownMasterAnalysisHeight));
        lane.header.update(analysisMask(juce::Uuid::null()), masterHeader.childLaneTint(),
                           pausedAnalysis.contains(juce::Uuid::null()));
    }
    masterHeader.setChildLaneAttachment(showMasterAnalysis || shownMasterAutomationHeight != 0);
    layoutMasterAutomation();
    if (juce::isPositiveAndBelow(pianoRow, static_cast<int>(trackHeaders.size())))
    {
        pianoRoll.setTrackAttachment(trackHeaders[static_cast<size_t>(pianoRow)]->childLaneTint(),
                                     timeline.pianoRollTop(pianoRow) + timeline.pianoRollHeight() <
                                         timeline.trackFamilyBounds(pianoRow).getBottom());
        const auto y = timeline.pianoRollTop(pianoRow);
        pianoRoll.setBounds(0, y, timeline.getWidth(), timeline.pianoRollHeight());
        const auto indent = trackHeaderIndent(pianoRow);
        pianoRoll.setSmallTrackIcon(appPreferences.smallTrackIcons);
        pianoRoll.noteNames().setBounds(indent, y - viewport.getViewPositionY(), headers.getWidth() - indent, timeline.pianoRollHeight());
    }
    repaint(laneDropArea().withLeft(0).withBottom(timelineAreaBottom()));
}

int Editor::trackIndex(const juce::Uuid& id) const
{
    for (int index = 0; index < timeline.trackCount(); ++index)
        if (timeline.trackId(index) == id) return index;
    return -1;
}

void Editor::syncHeaders(const Arrangement& project, bool taking)
{
    timeline.syncRows(project);
    while (trackHeaders.size() > project.tracks.size())
        trackHeaders.pop_back();
    while (trackHeaders.size() < project.tracks.size())
    {
        auto row = std::make_unique<TrackHeader>(static_cast<int>(trackHeaders.size()));
        row->showSelection = [this](int index) { return isHeaderSelected(index); };
        row->selected = [this](int index) { selectTrack(index); };
        row->selectionRequested = [this](int index, juce::ModifierKeys mods) {
            if (mods.isShiftDown() || mods.isCtrlDown())
            {
                timeline.extendTrackSelection(index, mods.isShiftDown());
                timeline.grabKeyboardFocus();
            }
            else
                selectTrack(index);
        };
        row->trackMarquee = [this](const juce::MouseEvent& event) {
            if (session.hasRecording()) return;
            const auto relative = event.getEventRelativeTo(&headers);
            if (!trackMarquee)
                trackMarquee = TrackMarquee{relative.getMouseDownPosition().translated(0, viewport.getViewPositionY()),
                                            relative.getPosition()};
            trackMarquee->cursor = relative.getPosition();
            updateTrackMarquee();
        };
        row->trackMarqueeEnded = [this] {
            trackMarquee.reset();
            repaint(headers.getBounds());
        };
        row->reorderLane = [this](int index, const juce::MouseEvent& event, bool finished) {
            dragTrackLane(index, event, finished);
        };
        row->setSmallTrackIcon(appPreferences.smallTrackIcons);
        row->cycleView = [this](int index) { cycleTrackView(index); };
        row->toggleTakeStack = [this](int index) {
            const auto project = session.arrangement();
            const auto versions = project.trackAlternatives.find(timeline.trackId(index));
            if (versions != project.trackAlternatives.end() && versions->second.recordingTakeCount() > 0)
                showTrackAlternatives(index, true);
            else
                toggleInlineTakes(index);
        };
        row->renamed = [this](int index, const juce::Uuid& id, const juce::String& name) {
            session.renameTrack(index, name, id);
            refreshDirty();
            updateControls();
        };
        row->badgeChanged = [this](int index, TrackBadge badge) {
            session.setTrackBadge(index, badge);
            refreshDirty();
            updateControls();
        };
        row->toggled = [this](int index, TrackHeader::Toggle kind) {
            if (kind == TrackHeader::Toggle::monitor)
            {
                if (session.toggleTrackMonitoring(index))
                {
                    refreshDirty();
                    updateControls();
                }
                return;
            }
            const auto tracks = session.arrangement().tracks;
            const auto& track = tracks[static_cast<size_t>(index)];
            if (kind == TrackHeader::Toggle::arm)
            {
                if (armed.erase(track.id) == 0 && trackRecordingProblem(track, assignedInputProblem(track), usesComputerMidi(tracks, track)) == nullptr)
                    armed.insert(track.id);
                updateControls();
                return;
            }
            auto mix = track.mix;
            if (kind == TrackHeader::Toggle::mute) mix.muted = !mix.muted;
            else if (kind == TrackHeader::Toggle::solo) mix.solo = !mix.solo;
            else mix.effectsEnabled = !mix.effectsEnabled;
            session.setTrackMix(index, mix);
            refreshDirty();
            updateControls();
            timeline.repaint();
        };
        row->adjusted = [this](int index, TrackHeader::Fader field, float value, bool undoable) {
            if (field == TrackHeader::Fader::gain && recordGain(index, juce::Decibels::decibelsToGain(value), undoable))
                return;
            adjustChannelFader(index, field, value, undoable);
        };
        row->openSettings = [this](int index) { showTrackSettings(index); };
        row->chooseInstrument = [this](int index) { chooseTrackInstrument(index); };
        row->editInstrument = [this](int index) { editTrackInstrument(index); };
        row->openEqualizer = [this](int index) { showEqualizer(index); };
        configureInlineInserts(*row, static_cast<int>(trackHeaders.size()));
        row->resizeTrack = [this](int index, int height) {
            if (session.hasRecording() || !juce::isPositiveAndBelow(index, timeline.trackCount()))
                return;
            const auto row = timeline.trackId(index);
            if (trackMotions.erase(row) != 0)
            {
                if (trackToReveal == row) trackToReveal.reset();
                animateLayout(juce::Time::getMillisecondCounterHiRes());
            }
            if (!timeline.setRowHeight(index, height))
                return;
            fitTimeline();
            layoutHeaders();
        };
        row->menuRequested = [this, index = static_cast<int>(trackHeaders.size())] { showTrackMenu(index); };
        row->wavTooltip = [this, index = static_cast<int>(trackHeaders.size())] {
            juce::String path;
            for (const auto& clip : session.snapshot())
            {
                if (clip.track != index)
                    continue;
                const auto file = timeline.audioPath(clip);
                if (file.isEmpty() || (path.isNotEmpty() && file != path))
                    return juce::String{};
                path = file;
            }
            return path;
        };
        row->scroll = [this](const juce::MouseWheelDetails& wheel) {
            viewport.setViewPosition(viewport.getViewPositionX(),
                viewport.getViewPositionY() - juce::roundToInt(wheel.deltaY * 180));
        };
        headers.addAndMakeVisible(*row);
        trackHeaders.push_back(std::move(row));
    }
    for (size_t i = 0; i < trackHeaders.size(); ++i)
    {
        const auto index = static_cast<int>(i);
        const auto& track = project.tracks[i];
        trackHeaders[i]->update(track, timeline.isTrackSelected(index), armed.contains(track.id), taking,
                                assignedInputProblem(track), usesComputerMidi(project.tracks, track));
        const auto versions = project.trackAlternatives.find(track.id);
        const auto recorded = versions == project.trackAlternatives.end() ? 0 : versions->second.recordingTakeCount();
        trackHeaders[i]->setTakeStack(recorded > 0 ? recorded : timeline.takeLaneCount(index),
                                      recorded == 0 && timeline.showsTakes(index), !taking, recorded > 0);
    }
    syncAutomationHeaders(project, taking);
    if (requestedMasterLanes != timeline.masterLaneHeights() && getWidth() > 0 && getHeight() > 0) resized();
    syncTakeHeaders(project, taking);
    syncGuitarTabs(project);
    syncAutoScoreHeaders(project, taking);
    layoutHeaders();
}

void Editor::selectTrack(int index)
{
    focusChildLane(nullptr);
    if (index != timeline.selectedTrack || timeline.hasMultipleTracksSelected())
        timeline.select(-1, index);
    timeline.grabKeyboardFocus();
}

std::optional<Track> Editor::selectedTrackData() const
{
    const auto project = session.arrangement();
    if (!juce::isPositiveAndBelow(timeline.selectedTrack, static_cast<int>(project.tracks.size())))
        return {};
    return project.tracks[static_cast<size_t>(timeline.selectedTrack)];
}
}
