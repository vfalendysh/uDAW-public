#include "Editor.h"
#include "../Application/AppHelpers.h"

namespace studio::app
{
void Editor::rememberProjectPanels()
{
    if (projectFile.existsAsFile())
    {
        const auto view = projectView();
        preferences.rememberProject(projectFile, AppPreferences::State::ProjectPanels{view.showMixer, view.showMasterEq}, view);
    }
}

NamedEditingView Editor::captureEditingView(juce::String name) const
{
    NamedEditingView saved;
    saved.name = std::move(name);
    saved.layout = projectView(false);
    for (const auto& track : session.arrangement().tracks) saved.trackOrder.push_back(track.id.toString());
    if (timeline.hasEditRange())
    {
        saved.rangeStart = timeline.editRange.start;
        saved.rangeEnd = timeline.editRange.end;
        for (const auto& track : timeline.rangeTracks) saved.rangeTracks.push_back(track.toString());
    }
    return saved;
}

bool Editor::recallEditingView(size_t index)
{
    if (!enabledCommand(viewEditingViews) || index >= editingViews.size()) return false;
    const auto& saved = editingViews[index];
    const auto project = session.arrangement();
    auto layout = saved.layout;
    layout.trackHeights.clear();
    for (size_t i = 0; i < project.tracks.size(); ++i)
    {
        const auto track = std::find(saved.trackOrder.begin(), saved.trackOrder.end(), project.tracks[i].id.toString());
        const auto offset = static_cast<size_t>(track - saved.trackOrder.begin());
        layout.trackHeights.push_back(offset < saved.layout.trackHeights.size() ? saved.layout.trackHeights[offset]
                                                                               : timeline.targetTrackHeight(static_cast<int>(i)));
    }
    layout.trackFolders = projectView(false).trackFolders;
    for (auto& folder : layout.trackFolders)
    {
        const auto old = std::find_if(saved.layout.trackFolders.begin(), saved.layout.trackFolders.end(),
                                      [&](const auto& candidate) { return candidate.id == folder.id; });
        if (old != saved.layout.trackFolders.end())
        {
            folder.collapsed = old->collapsed;
            folder.size = old->size;
        }
    }

    finishLayoutAnimation();
    closePianoRoll();
    restorePinnedTracks(layout);
    timeline.restoreRows(project, layout);
    timeline.setInlineOrders(layout.inlineLaneOrders);
    reverseMasterAutomation = layout.reverseMasterAutomation;
    session.syncTrackFolders(timeline.folders());
    restoreAnalysisLanes(layout);
    masterHeight = restoredTrackHeight(layout.masterHeight, layout.usesCompactTrackLayout, true);
    masterBefore = juce::Uuid(layout.masterBefore);
    timeline.pixelsPerSecond = std::clamp(layout.zoom, Timeline::minimumPixelsPerSecond, Timeline::maximumPixelsPerSecond);
    bar.scale = timeline.pixelsPerSecond;
    mixerView.restoreLayout(layout);
    setMixerVisible(layout.showMixer);
    setDeviceDockVisible(layout.showDeviceDock);
    restoreMuse(project, layout);
    mixerView.setMasterEqualizerOpen(layout.showMasterEq);
    mixerView.setMasterSpectrumEnabled(layout.showMasterSpectrum);
    setAssistantVisible(layout.showAssistant && !layout.showProjectHistory);
    setProjectHistoryVisible(layout.showProjectHistory);
    arrangementNavigator.setVisible(layout.showArrangementNavigator && !assistant.isVisible() && !projectHistory.isVisible());
    chordLane.setVisible(layout.showChords);
    overrideLane.setVisible(layout.showOverrides);
    if (layout.pianoTrack.isNotEmpty())
    {
        const auto track = juce::Uuid(layout.pianoTrack);
        const auto owner = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& item) {
            return item.id == track && item.isMidi;
        });
        if (owner != project.tracks.end())
        {
            pianoRollOwner = track;
            if (layout.pianoClip.isNotEmpty()) pianoRollClip = juce::Uuid(layout.pianoClip);
            timeline.setPianoRollHeight(layout.pianoHeight > 0 ? layout.pianoHeight : PianoRoll::height);
        }
    }
    timeline.clearEditRange();
    if (saved.rangeEnd > saved.rangeStart)
    {
        for (const auto& id : saved.rangeTracks)
        {
            const auto track = juce::Uuid(id);
            const auto row = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& item) { return item.id == track; });
            if (row != project.tracks.end() && !timeline.trackHidden(static_cast<int>(row - project.tracks.begin())))
                timeline.rangeTracks.push_back(track);
        }
        if (!timeline.rangeTracks.empty()) timeline.editRange = {saved.rangeStart, saved.rangeEnd};
    }
    updateControls();
    fitTimeline();
    resized();
    pianoRoll.restoreView(layout.pianoDivision, layout.pianoScroll, layout.pianoDrumGrid);
    viewport.setViewPosition(timeline.xAt(std::clamp(layout.scrollTime, 0.0, Session::maxTime + 65.0)), std::max(0, layout.scrollY));
    if (layout.mixerScrollX >= 0) mixerView.restoreScrollPosition(layout.mixerScrollX);
    setStatus(trf("Recalled editing view {0}.", {saved.name}));
    return true;
}

void Editor::showEditingViews()
{
    juce::PopupMenu menu, replace, remove;
    menu.addItem(1, tr("Save current editing view..."), editingViews.size() < NamedEditingView::limit);
    if (!editingViews.empty()) menu.addSeparator();
    for (size_t i = 0; i < editingViews.size(); ++i)
    {
        const auto index = static_cast<int>(i);
        const auto& name = editingViews[i].name;
        juce::PopupMenu::Item item(name);
        item.itemID = 100 + index;
        item.shortcutKeyDescription = "Ctrl+Alt+" + juce::String(index + 1);
        menu.addItem(std::move(item));
        replace.addItem(200 + index, name);
        remove.addItem(300 + index, name);
    }
    if (!editingViews.empty())
    {
        menu.addSeparator();
        menu.addSubMenu(tr("Replace with current view"), replace);
        menu.addSubMenu(tr("Delete editing view"), remove);
    }
    const juce::Component::SafePointer<Editor> safe(this);
    menu.showMenuAsync({}, [safe, file = projectFile](int action) {
        if (!safe || action == 0 || safe->projectFile != file || !safe->enabledCommand(viewEditingViews)) return;
        if (action == 1)
        {
            safe->promptText("Save editing view", "View name", {}, 80, {}, [safe](juce::String name) {
                if (!safe || !safe->enabledCommand(viewEditingViews) || safe->editingViews.size() >= NamedEditingView::limit) return;
                if (std::any_of(safe->editingViews.begin(), safe->editingViews.end(), [&](const auto& view) { return view.name.equalsIgnoreCase(name); }))
                {
                    safe->setStatus("An editing view already has that name.");
                    return;
                }
                safe->editingViews.push_back(safe->captureEditingView(std::move(name)));
                ++safe->editingViewRevision;
                safe->refreshDirty();
            });
            return;
        }
        const auto index = static_cast<size_t>(action % 100);
        if (index >= safe->editingViews.size()) return;
        if (action < 200)
        {
            safe->recallEditingView(index);
            return;
        }
        if (action < 300)
            safe->editingViews[index] = safe->captureEditingView(safe->editingViews[index].name);
        else
            safe->editingViews.erase(safe->editingViews.begin() + static_cast<ptrdiff_t>(index));
        ++safe->editingViewRevision;
        safe->refreshDirty();
    });
}
}
