#include "Editor.h"
#include "../Bounce.h"
#include "EditorProjectJobs.h"
#include "../Application/AppHelpers.h"
#include "../AudioPreviewPane.h"
#include "../AutoLooperView.h"

namespace studio::app
{
Editor::Editor(const juce::File& preferencesFile, bool discoverBundledPlugins)
    : preferences(preferencesFile),
      assistantHistoryFolder(preferencesFile.getSiblingFile("AI History")),
      pluginCatalog(std::make_shared<PluginCatalog>(preferencesFile.getSiblingFile("VST3 Catalog.xml"))),
      looperSettingsFile(preferencesFile.getSiblingFile("Auto Looper Settings.udaw")),
      recoveryRoot(preferencesFile.getParentDirectory().getChildFile("Recovery")),
      recoveryFolder(recoveryRoot.getChildFile(juce::Uuid().toString())),
      recoveryLock(recoveryLockName(recoveryFolder))
{
    const auto savedPreferences = preferences.read();
    if (discoverBundledPlugins) pluginCatalog->scanBundled();
    appPreferences = savedPreferences.settings;
    preferredTrackSidebarWidth = savedPreferences.trackSidebarWidth;
    ownsRecoveryFolder = recoveryLock.enter(0);
    setWantsKeyboardFocus(true);
    layoutTimer.frame = [this](double at) { animateLayout(at); };
    for (auto* button : { &saveButton, &mixerButton, &consoleButton, &museButton, &tunerButton, &autoLooperButton, &assistantButton, &back, &forward, &stop, &play, &record, &clickButton, &meterMenu,
                          &countInButton, &countInMenu, &snapButton, &snapMenu, &zoomOut, &zoomIn, &followButton })
        addAndMakeVisible(*button);
    setUiTitle(projectSaveSpinner, "Saving project...");
    projectSaveSpinner.setColour(juce::Label::textColourId, text);
    addChildComponent(projectSaveSpinner);
    addAndMakeVisible(clock);
    addAndMakeVisible(outputFace);
    outputVolume.setTitle(tr("Output volume"));
    outputVolume.setSliderStyle(juce::Slider::LinearHorizontal);
    outputVolume.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    outputVolume.setLookAndFeel(&outputFaderLook);
    outputVolume.setRange(0, 100, 1);
    outputVolume.setTextValueSuffix("%");
    outputVolume.setDoubleClickReturnValue(true, 100);
    outputVolume.setValue(appPreferences.outputVolume, juce::dontSendNotification);
    session.setOutputVolume(appPreferences.outputVolume);
    looperSession.setOutputVolume(appPreferences.outputVolume);
    outputVolumeHint.setInterceptsMouseClicks(false, false);
    outputVolumeHint.setAllowedPlacement(juce::BubbleComponent::above | juce::BubbleComponent::below);
    addChildComponent(outputVolumeHint);
    outputVolume.onValueChange = [this] {
        appPreferences.outputVolume = juce::roundToInt(outputVolume.getValue());
        session.setOutputVolume(appPreferences.outputVolume);
        looperSession.setOutputVolume(appPreferences.outputVolume);
        updateOutputLevel();
        showOutputVolumeHint();
        volumeChangeTime = juce::Time::getMillisecondCounter();
    };
    addAndMakeVisible(outputVolume);
    addAndMakeVisible(outputSpeaker);
    for (auto* label : {&outputDeviceLabel, &outputLevelLabel})
    {
        label->setBorderSize({});
        label->setMinimumHorizontalScale(1.0f);
        label->setFont(juce::FontOptions(10.0f));
    }
    outputDeviceLabel.setJustificationType(juce::Justification::centredLeft);
    outputLevelLabel.setJustificationType(juce::Justification::centredRight);
    outputLevelLabel.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(outputDeviceLabel);
    addAndMakeVisible(outputLevelLabel);
    updateOutputLevel();
    addChildComponent(songTimeBar);
    addChildComponent(performance);
    performance.setColour(juce::Label::textColourId, secondary);
    performance.setFont(juce::FontOptions(11.0f));
    performance.setBorderSize({});
    performance.setMinimumHorizontalScale(1.0f);
    performance.setJustificationType(juce::Justification::centredLeft);
    setUiTooltip(performance, "uDAW memory and CPU usage");
    saveButton.onClick = [this] { if (enabledCommand(fileSave)) saveProject(); };
    mixerButton.onClick = [this] { runCommand(viewMixer); };
    consoleButton.setComponentID("mixing-console-toggle");
    consoleButton.onClick = [this] { runCommand(viewMixingConsole); };
    museButton.setComponentID("muse-toggle");
    museButton.onClick = [this] {
        setMuseVisible(!museButton.getToggleState(), true);
        resized();
        repaint();
        rememberProjectPanels();
    };
    muse.closeRequested = [this] { if (museButton.getToggleState()) museButton.onClick(); };
    muse.requestAnalysis = [this] {
        analyseMuse();
        rememberProjectPanels();
    };
    muse.viewChanged = [this] { rememberProjectPanels(); };
    muse.laneLayoutChanged = [this] {
        resized();
        repaint();
    };
    muse.stopAudition = [this] { stopMuseAudition(); };
    muse.auditionSketch = [this](const MuseSketch& steps, bool arpeggio, bool includePhrase) {
        auditionMuse(steps, arpeggio, includePhrase);
    };
    muse.commitSketch = [this](const MuseSketch& steps, bool asMidi, bool arpeggio) {
        const auto project = session.arrangement();
        writeMuseSketch(steps, project.timing().quarterAtTime(timeline.snapTime(session.position())), asMidi, arpeggio);
    };
    addChildComponent(muse);
    tunerButton.onClick = [this] { runCommand(viewTuner); };
    autoLooperButton.onClick = [this] { runCommand(viewAutoLooper); };
    assistantButton.onClick = [this] { runCommand(viewAssistant); };
    addChildComponent(projectHistory);
    projectHistory.dismiss = [this] { showProjectHistory(); };
    projectHistory.saveMilestone = [this] { showSaveMilestone(); };
    projectHistory.restoreMilestone = [this](const ProjectMilestone& milestone) { restoreMilestone(milestone); };
    projectHistory.copyMilestone = [this](ProjectMilestone milestone) { saveMilestoneCopy(milestone); };
    projectHistory.copyEdit = [this](int row, uint64_t revision, uint64_t settings) {
        saveEditCopy(row, revision, settings);
    };
    projectHistory.refreshEdits = [this] { refreshEditHistory(); };
    projectHistory.jumpToEdit = [this](int row, uint64_t revision, uint64_t settings) {
        applyHistoryChange([&] { return session.jumpToEdit(row, revision, settings); });
    };
    addChildComponent(assistant);
    addChildComponent(assistantDivider);
    assistantDivider.setAlwaysOnTop(true);
    assistantDivider.resizeChat = [this](int left) {
        assistantWidth = juce::jlimit(255, std::max(255, assistantWidthLimit), getWidth() - left - AiChatDivider::width / 2);
        resized();
    };
    assistantDivider.resetWidth = [this] { assistantWidth = sidePanelWidth; resized(); };
    assistant.toggleDock = [this] { setAssistantFloating(!assistantFloating); assistant.focusPrompt(); };
    assistant.setup = [this] { showAppSettings(AppSettingsView::Page::assistant); };
    assistant.requestEdit = [this](const juce::String& command, bool arrange) { return requestAssistantEdit(command, arrange); };
    assistant.applyEdit = [this] { applyAssistantEdit(); };
    assistant.cancelEdit = [this] {
        finishAssistantTurn("Edit canceled.", ai::ConversationOutcome::canceled);
        assistant.focusPrompt();
    };
    arrangementOverlay.setAlwaysOnTop(true);
    addAndMakeVisible(arrangementOverlay);
    toast.setAlwaysOnTop(true);
    fileToast.setAlwaysOnTop(true);
    addChildComponent(toast);
    addChildComponent(fileToast);
    toast.onHide = fileToast.onHide = [this] { layoutToast(); };
    addChildComponent(exportProgress);
    addChildComponent(projectLoading);
    exportProgress.onCancel = [this] {
        if (exportJob) exportJob->cancelled.store(true, std::memory_order_relaxed);
    };
    addAndMakeVisible(masterHeader);
    addAndMakeVisible(masterOutput);
    styleButton(newProjectButton);
    timeline.addChildComponent(newProjectButton);
    newProjectButton.setBounds(20, 74, 150, 30);
    newProjectButton.onClick = [this] { runCommand(fileNewProject); };
    timeline.addChildComponent(pianoRoll);
    headers.addChildComponent(pianoRoll.noteNames());
    pianoRoll.canCleanTrack = [this](const juce::Uuid& id) {
        return timeline.selectedTrack >= 0 && trackIndex(id) == timeline.selectedTrack && enabledCommand(trackCleanMidi);
    };
    pianoRoll.cleanTrack = [this](const juce::Uuid&) { runCommand(trackCleanMidi); };
    pianoRoll.closing = [this] { closePianoRoll(); };
    pianoRoll.openPads = [this](const juce::Uuid& id) {
        const auto index = trackIndex(id);
        if (index < 0) return;
        selectTrack(index);
        showDrumPads();
    };
    pianoRoll.generateDrums = [this](const juce::Uuid& id) {
        const auto index = trackIndex(id);
        if (index < 0) return;
        selectTrack(index);
        showMidiGenerator(false);
    };
    pianoRoll.editDrumSteps = [this](const juce::Uuid& id, const juce::Uuid& clipId) {
        const auto index = trackIndex(id);
        if (index < 0) return;
        selectTrack(index);
        auto clip = findMidiClip(clipId);
        showDrumSteps(clip && clip->track == id && clip->steps ? std::move(clip) : std::nullopt);
    };
    pianoRoll.editDrummerRegion = [this](const juce::Uuid& id, const juce::Uuid& clipId) {
        if (auto clip = findMidiClip(clipId); clip && clip->track == id)
            showDrummerRegion(std::move(*clip));
    };
    pianoRoll.chooseClip = [this](const juce::Uuid& id) {
        const auto row = timeline.pianoRollRow();
        if (row < 0 || session.hasRecording())
            return false;
        pianoRollClip = id;
        timeline.selectMidi(id, row);
        return true;
    };
    pianoRoll.createClip = [this](double beat) {
        if (const auto row = timeline.pianoRollRow(); row >= 0)
            openPianoRoll(row, {}, bar.timing().timeAtQuarter(beat));
    };
    pianoRoll.resizeHeight = [this](int height) {
        if (timeline.setPianoRollHeight(height))
            fitTimeline();
    };
    pianoRoll.status = [this](const juce::String& message) { setStatus(message); };
    pianoRoll.eventListRequested = [this](const juce::Uuid& id) { showMidiEventList(id); };
    pianoRoll.transformRequested = [this](const juce::Uuid& id, const std::set<int>& notes, double grid) {
        showNoteTransform(id, notes, grid);
    };
    pianoRoll.edited = [this](const juce::Uuid& id, const std::shared_ptr<const MidiPattern>& source, MidiPattern pattern) {
        const auto project = session.arrangement();
        const auto current = std::find_if(project.midiClips.begin(), project.midiClips.end(),
            [&](const auto& clip) { return clip.id == id; });
        if (current == project.midiClips.end() || current->pattern != source) return false;
        auto clip = *current;
        if (pattern.beats > clip.pattern->beats)
        {
            if (pattern.beats > midiNoteResizeLimit(project, clip)) return false;
            clip.length = pattern.beats;
        }
        clip.drummer.reset();
        clip.band.reset();
        clip.steps.reset();
        clip.pattern = std::make_shared<const MidiPattern>(std::move(pattern));
        const auto changed = session.editMidiClips({std::move(clip)}, {}, project.revision);
        if (changed) midiEdited();
        return changed;
    };
    pianoRoll.preview = [this](int note, bool on) {
        if (pianoRollOwner)
        {
            const auto channel = pianoRoll.noteChannel();
            session.previewPianoRollMidi(*pianoRollOwner,
                on ? juce::MidiMessage::noteOn(channel, note, static_cast<juce::uint8>(100))
                   : juce::MidiMessage::noteOff(channel, note), pianoRoll.isDrumGrid());
        }
    };
    styleChannelTitle(mixerTitle);
    setUiCaption(mixerTitle, "Mixer");
    mixerTitle.setInterceptsMouseClicks(false, false);
    mixerBadge.setInterceptsMouseClicks(false, false);
    addChildComponent(mixerBackdrop);
    addChildComponent(mixerBadge);
    addChildComponent(mixerTitle);
    addChildComponent(mixerClose);
    addChildComponent(mixerMix);
    addChildComponent(mixerReference);
    mixerMix.setButtonText("A");
    mixerReference.setButtonText("B");
    mixerMix.onClick = [this] { selectMixerReference(false); };
    mixerReference.onClick = [this] { selectMixerReference(true); };
    mixerClose.onClick = [this] { if (mixerOpen) showMixer(); };
    addChildComponent(mixerView);
    static_assert(MasterVisualizer::mixerModeCount == AppPreferences::masterVisualizationCount);
    masterVisualizer.configure(appPreferences.masterVisualization, appPreferences.showMasterVisualization);
    masterVisualizer.resetPeakSignal = [this] { session.resetMasterPeakHold(); };
    bindAnalyzer(masterVisualizer, std::nullopt);
    masterVisualizer.changed = [this](int mode, bool enabled) {
        appPreferences.masterVisualization = mode;
        appPreferences.showMasterVisualization = enabled;
        if (!preferences.saveMasterVisualization(mode, enabled))
            setStatus("Could not save settings.");
    };
    addChildComponent(masterVisualizer);
    masterVisualizer.addMouseListener(this, true);
    mixerView.adjusted = [this](int index, MixSettings::Fader field, float value, bool first) {
        adjustChannelFader(index, field, value, first);
    };
    mixerView.writeGain = [this](int index, float gain, bool first) { return recordGain(index, gain, first); };
    mixerView.changed = [this](int index, const MixSettings& mix, bool undoable) {
        if (index < 0) session.setMasterMix(mix, undoable);
        else session.setTrackMix(index, mix, undoable);
        refreshDirty();
        updateControls();
    };
    mixerView.settings = [this](int index) { showTrackSettings(index); };
    mixerView.openEqualizer = [this](int index) { showMixerEqualizer(index); };
    mixerView.equalizerChanged = [this](const std::optional<juce::Uuid>& id, const GraphicEq& eq, bool undoable) {
        setEqualizer(id, eq, undoable);
    };
    mixerView.channelSelected = [this](int index) { selectMixerChannel(index); };
    mixerView.contextMenu = [this](int index) { showTrackMenu(index, true); };
    mixerView.widthsChanged = [this] { rememberProjectPanels(); };
    clickButton.setClickingTogglesState(true);
    countInButton.setClickingTogglesState(true);
    countInButton.setToggleState(true, juce::dontSendNotification);
    updateCountInMenu();
    snapButton.setClickingTogglesState(true);
    snapButton.setToggleState(true, juce::dontSendNotification);
    updateSnap();
    followButton.setClickingTogglesState(true);
    followButton.setToggleState(true, juce::dontSendNotification);
    clickButton.onClick = [this] { session.setClick(clickButton.getToggleState()); };
    meterMenu.onClick = [this] { chooseTimeSignature(); };
    countInMenu.onClick = [this] { chooseCountIn(); };
    snapButton.onClick = [this] { updateSnap(); };
    snapMenu.onClick = [this] { chooseSnap(); };
    followButton.onClick = [this] { followPlayhead(); };
    zoomIn.onClick = [this] { zoom(1); };
    zoomOut.onClick = [this] { zoom(-1); };
    clock.onTempoChanged = [this](double bpm) { changeLocalTiming(bpm, {}); };

    // Keep horizontal wheel scrolling in the viewport, but place the thumb
    // below the pinned rows that share its time axis.
    viewport.setScrollBarsShown(true, false, false, true);
    timelineScrollbar.setAutoHide(false);
    timelineScrollbar.setSingleStepSize(viewport.getHorizontalScrollBar().getSingleStepSize());
    timelineScrollbar.onPositionChanged = [this](double x) {
        viewport.setViewPosition(juce::roundToInt(x), viewport.getViewPositionY());
    };
    addChildComponent(timelineScrollbar);
    viewport.setViewedComponent(&timeline, false);
    addAndMakeVisible(viewport);
    addAndMakeVisible(headers);
    addAndMakeVisible(bar);
    addChildComponent(overrideLane);
    overrideLane.menu = [this](int section, int target) { showOverrideMenu(section, target); };
    overrideLane.edit = [this](int number) { editOverrideSection(number); };
    overrideLane.split = [this](int number) { splitOverrideSection(number); };
    overrideLane.playhead = [this] { return session.position(); };
    addChildComponent(chordLane);
    chordLane.choose = [this](double beat, bool menu) { chooseChord(beat, menu); };
    chordLane.receiveMuse = [this](MuseSketch steps, double beat) {
        const auto timing = bar.timing();
        writeMuseSketch(steps, timing.quarterAtTime(timeline.snapTime(timing.timeAtQuarter(beat))), false, false);
    };
    viewport.changed = [this](juce::Rectangle<int> visible) {
        timelineScrollbar.setCurrentRange(visible.getX(), visible.getWidth(), juce::dontSendNotification);
        pinnedOverview.repaint();
        layoutHeaders();
        bar.offset = visible.getX();
        bar.repaint();
        overrideLane.scroll(visible.getX());
        chordLane.scroll(visible.getX());
        syncMasterView();
    };
    masterOutput.waveformChanged = [this] { fitTimeline(); };
    masterOutput.selected = [this] { selectMixerChannel(-1); };
    bar.seek = timeline.onSeek = [this](double value) { seekPlayhead(value); };
    songTimeBar.seek = [this](double value) { seekPlayhead(value, true); };
    bar.rangeChanged = [this](TimeRange range) { changeRange(range); };
    bar.markerMoved = [this](int index, double time, uint64_t revision) {
        const auto project = session.arrangement();
        if (session.hasRecording() || project.revision != revision ||
            !juce::isPositiveAndBelow(index, static_cast<int>(project.markers.size())))
            return;
        auto marker = project.markers[static_cast<size_t>(index)];
        if (marker.end || marker.time == time)
            return;
        marker.time = time;
        session.setMarker(std::move(marker), index);
        midiEdited();
    };
    bar.sectionReordered = [this](int from, int destination, uint64_t revision) {
        if (session.revision() != revision) return;
        const auto error = session.reorderSection(from, destination);
        if (error.isNotEmpty()) { setStatus(error); return; }
        clearAudition();
        timeline.select(-1, timeline.selectedTrack);
        seekPlayhead(session.arrangement().range.start);
        midiEdited();
        setStatus("Reordered song sections.");
    };
    bar.menu = [this](double time, int x) { showRulerMenu(time, x); };
    connectGuitarTabs();
    timeline.onLayoutChange = [this] { fitTimeline(); };
    headers.addMouseListener(this, true);
    timeline.addMouseListener(this, true);
    timeline.onSelectionChange = [this] { focusChildLane(nullptr); masterSelected = false; updateControls(); };
    addChildComponent(pinnedOverview);
    setUiTitle(pinnedOverview, "Pinned tracks");
    pinnedOverview.clicked = [this](const juce::MouseEvent& event) {
        const auto index = pinnedScrollRow + event.y / pinnedTrackRowHeight();
        if (!juce::isPositiveAndBelow(index, pinnedOverviewRows.size())) return;
        const auto id = pinnedOverviewRows[static_cast<size_t>(index)];
        if (event.mods.isPopupMenu())
        {
            DawMenu menu{appPreferences.keyBindings};
            menu.addItem(1, "Unpin tracks");
            menu.showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), id](int result) {
                if (safe && result == 1 && safe->pinnedTrackIds.contains(id)) safe->togglePinnedTracks({id});
            });
            return;
        }
        if (session.hasRecording()) return;
        if (event.x >= headers.getRight())
        {
            seekPlayhead(timeline.timeAt(event.x - headers.getRight() + viewport.getViewPositionX()));
            return;
        }
        const auto track = trackIndex(id);
        if (track < 0) return;
        if (const auto* folder = timeline.folderAt(track); folder && folder->collapsed)
            toggleTrackFolder(folder->id);
        selectTrack(track);
        scrollTrackIntoView(track);
    };
    pinnedOverview.draw = [this](juce::Graphics& g) { paintPinnedTracks(g); };
    addChildComponent(pinnedScrollbar);
    pinnedScrollbar.onPositionChanged = [this](double start) {
        const auto shown = pinnedOverview.getHeight() / pinnedTrackRowHeight();
        pinnedScrollRow = std::clamp(juce::roundToInt(start), 0, std::max(0, static_cast<int>(pinnedOverviewRows.size()) - shown));
        pinnedOverview.repaint();
    };
    addChildComponent(arrangementNavigator);
    arrangementNavigator.select = [this](int track) {
        if (!juce::isPositiveAndBelow(track, timeline.trackCount()) || timeline.trackHiddenIndividually(track)) return;
        if (const auto* folder = timeline.folderAt(track); folder && folder->collapsed)
            toggleTrackFolder(folder->id);
        if (timeline.selectedTrack != track) timeline.select(-1, track);
        scrollTrackIntoView(track);
    };
    arrangementNavigator.jump = [this](double time) {
        if (!session.hasRecording()) session.seek(time);
        viewport.setViewPosition(std::max(0, timeline.xAt(time) - viewport.getViewWidth() / 2),
                                 viewport.getViewPositionY());
        syncNavigatorPosition();
        timeline.repaint();
        bar.repaint();
    };
    setUiTitle(songOverview, "Song overview");
    setUiTooltip(songOverview, "Click or drag to jump through the song.");
    songOverview.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    addChildComponent(songOverview);
    addChildComponent(computerKeyboard);
    computerKeyboard.send = [this](const juce::Uuid& id, int pitch, int velocity) {
        if (velocity > 0 && (editorClosing || projectOpenJob || isCurrentlyBlockedByAnotherModalComponent())) return;
        session.receiveMidiForTrack(id, velocity > 0 ? juce::MidiMessage::noteOn(1, pitch, static_cast<juce::uint8>(velocity))
                                                    : juce::MidiMessage::noteOff(1, pitch));
    };
    computerKeyboard.close = [this] { toggleVirtualKeyboard(); };
    addChildComponent(effectsRack);
    effectsRack.closeDock.onClick = [this] { runCommand(viewDeviceDock); };
    effectsRack.commitDeviceEdit = [this](juce::Uuid channel, const PluginHistoryEdit& edit) {
        if (!editorClosing && session.keepPluginEditorState(channel, edit)) refreshDirty();
    };
    effectsRack.deviceDrag = [this](const juce::Uuid& track, const juce::Uuid& slot) { return startDeviceDrag(track, slot); };
    effectsRack.deviceDrop = [this](const DeviceDrag& source, const DeviceDrop& destination, bool commit) {
        return receiveDeviceDrop(source, destination, commit);
    };
    effectsRack.add.onClick = [this] { chooseTrackInsert(effectsRackChannel(), effectsRack.add); };
    effectsRack.macros.onClick = [this] { if (effectsRackChannel() >= 0) showHostMacros(); };
    effectsRack.modulation.onClick = [this] { showHostModulation(); };
    effectsRack.requested = [this](int index, InsertAction action) {
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<Editor>(this), action,
                                        owner = effectsRack.displayedTrack(), slot = effectsRack.displayedSlot(index)] {
            if (!safe || slot.isNull() || !safe->effectsRack.isShowing() || safe->effectsRack.displayedTrack() != owner) return;
            const auto project = safe->session.arrangement();
            const auto& channel = safe->rackTrack(project);
            if (channel.id != owner) return;
            const auto it = std::find_if(channel.plugins.begin(), channel.plugins.end(), [&](const PluginSlot& item) {
                return item.id == slot;
            });
            if (it != channel.plugins.end())
                safe->editTrackInsert(safe->effectsRackChannel(), static_cast<int>(it - channel.plugins.begin()), action);
        });
    };
    effectsRack.changeParameter = [this](int index, const std::shared_ptr<PluginRuntime>& runtime,
                                         const juce::String& parameter, float value, const juce::MemoryBlock* opening) {
        if (session.hasRecording() || settingsWindow) return;
        const auto project = session.arrangement();
        const auto& channel = rackTrack(project);
        if (channel.id != effectsRack.displayedTrack() || channel.frozen ||
            !juce::isPositiveAndBelow(index, channel.plugins.size())) return;
        const auto& slot = channel.plugins[static_cast<size_t>(index)];
        if (slot.live != runtime || slot.bypassed || !insertAvailable(slot)) return;
        if (opening)
        {
            if (runtime->captureState() != *opening && session.keepPluginEditorState(channel.id,
                {runtime, std::make_shared<juce::MemoryBlock>(*opening)}))
                repaint();
        }
        else runtime->setPatchParameter(parameter, value);
    };
    songOverview.setVisible(appPreferences.showAnalyzerOverview);
    trackQuickActions.back().setToggleState(songOverview.isVisible(), juce::dontSendNotification);
    songOverview.jump = arrangementNavigator.jump;
    timeline.onWaveformEditor = [this](int index) { showWaveformEditor(index); };
    timeline.onPianoRoll = [this](int index, std::optional<juce::Uuid> id, double time) {
        if (id && timeline.pianoRollRow() == index) closePianoRoll();
        else openPianoRoll(index, id, time);
    };
    timeline.onMidiMenu = [this](int index, std::optional<juce::Uuid> id, double time) { showMidiMenu(index, id, time); };
    timeline.onAutomationMenu = [this](const auto& id, auto parameter, auto point) { showAutomationMenu(id, parameter, point); };
    timeline.onPluginAutomationMenu = [this](const auto& key, auto point) { showPluginLaneMenu(key, point); };
    timeline.onEdited = [this] { refreshDirty(); updateControls(); };
    timeline.onClipsMoved = [this] { clearAudition(); };
    timeline.onDropRejected = [this] { setStatus("The clip could not be placed there."); };
    timeline.onNewTrackClipDrop = [this](const Session::ClipTrackDrop& drop, uint64_t revision) { dropClipsOnNewTracks(drop, revision); };
    timeline.onNewTrackClipDropRejected = [this](const juce::String& error) { setStatus(error); };
    timeline.onCycleView = [this](int index) { cycleTrackView(index); };
    timeline.onTrackMenu = [this](int index) { showTrackMenu(index >= 0 ? index : MixerView::backgroundChannel); };
    timeline.onClipMenu = [this](juce::Point<int> pointer) { showClipMenu(pointer); };
    timeline.canDragToSampler = [this] { return samplerWindow && samplerWindow->isVisible(); };
    timeline.canDragToClipLauncher = [this] { return clipLauncherWindow && clipLauncherWindow->isVisible(); };
    timeline.onRangeMenu = [this](juce::Point<int> pointer) { showTrackRangeMenu(pointer); };
    timeline.onRangeMove = [this](double destination) { applyTrackRange(Session::RangeEdit::move, destination); };
    timeline.onClipOverrides = [this](juce::Point<int> pointer) { showClipOverrides(pointer); };
    timeline.onCompSource = [this](CompSource source, double length) { showTakePicker(source, length); };
    timeline.onTakeSwipe = [this](int index, TimeRange range) { commitTake(index, range); };
    timeline.onMidiTakeSwipe = [this](const juce::Uuid& id, TimeRange range) { commitMidiTake(id, range); };
    timeline.onTrimMessage = [this](const juce::String& message) { setStatus(message); };
    timeline.onStretchEdge = [this](int index, Clip clip, TimeRange range, uint64_t revision) {
        clip.start = range.start;
        startAudioStretch(index, std::move(clip), range.length(), revision);
    };
    headers.menuRequested = [this] { showTrackMenu(MixerView::backgroundChannel); };
    for (auto& button : trackQuickActions) addAndMakeVisible(button);
    trackQuickActions[smallerAction].onClick = [this] { setAllTrackViewHeights(TrackHeightAction::smaller); };
    trackQuickActions[largerAction].onClick = [this] { setAllTrackViewHeights(TrackHeightAction::larger); };
    const auto bindTrackAction = [this](QuickAction action, int command) {
        trackQuickActions[action].onClick = [this, command] {
            if (enabledCommand(command)) runCommand(command);
        };
    };
    bindTrackAction(newFolderAction, trackCreateFolder);
    bindTrackAction(showRowsAction, viewShowAllTracks);
    bindTrackAction(chordsAction, viewChordTrack);
    bindTrackAction(overridesAction, viewOverrideTrack);
    bindTrackAction(overviewAction, viewAnalyzerOverview);
    timeline.onZoom = [this](int direction) { zoom(direction); };
    play.onClick = [this] { togglePlayback(); };
    back.onClick = [this] { jump(-1); };
    forward.onClick = [this] { jump(1); };
    for (auto* button : {&back, &forward})
    {
        button->setTriggeredOnMouseDown(true);
        button->setRepeatSpeed(325, 140, 85);
    }
    setUiTooltip(back, "Back one bar. Hold to continue seeking.");
    setUiTooltip(forward, "Forward one bar. Hold to continue seeking.");
    stop.onClick = [this] {
        if (session.hasRecording()) stopTake();
        else if (!endInlineTakeAudition()) { session.stop(); followPlayhead(true); }
        timerCallback();
    };
    record.onClick = [this] { toggleRecording(); };
    masterHeader.toggled = [this](int, TrackHeader::Toggle kind) {
        auto mix = session.arrangement().master.mix;
        if (kind == TrackHeader::Toggle::mute)
            session.setMasterMute(!mix.muted);
        else if (kind == TrackHeader::Toggle::fx)
        {
            mix.effectsEnabled = !mix.effectsEnabled;
            session.setMasterMix(mix);
        }
        refreshDirty();
        updateControls();
    };
    masterHeader.adjusted = [this](int, TrackHeader::Fader field, float value, bool undoable) {
        adjustChannelFader(-1, field, value, undoable);
    };
    configureInlineInserts(masterHeader, -1);
    masterHeader.openSettings = [this](int) { showTrackSettings(-1); };
    masterHeader.openEqualizer = [this](int) { showEqualizer(-1); };
    masterHeader.menuRequested = [this] { showTrackMenu(-1); };
    masterHeader.setSmallTrackIcon(appPreferences.smallTrackIcons);
    masterHeader.showSelection = [this](int index) { return isHeaderSelected(index); };
    masterHeader.selected = [this](int) {
        selectMixerChannel(-1);
        timeline.grabKeyboardFocus();
    };
    masterHeader.scroll = [this](const juce::MouseWheelDetails& wheel) {
        viewport.setViewPosition(viewport.getViewPositionX(),
                                 viewport.getViewPositionY() - juce::roundToInt(wheel.deltaY * 180));
    };
    masterHeader.reorderLane = [this](int index, const juce::MouseEvent& event, bool finished) {
        dragTrackLane(index, event, finished);
    };
    masterHeader.resizeTrack = [this](int, int height) { resizeMaster(height); };
    masterHeader.cycleView = [this](int) {
        resizeMaster(nextTrackViewHeight(masterHeight, returningMasterView, minimumExpandedTrackHeight), true);
    };

    addAndMakeVisible(trackSidebarDivider);
    // The resize target reaches one pixel under the last quick action.
    trackQuickActions.back().toFront(false);
    trackSidebarDivider.onResize = [this](int requested) {
        const auto width = juce::jlimit(AppPreferences::minimumTrackSidebarWidth, trackSidebarWidthLimit, requested);
        if (width == headers.getRight()) return;
        preferredTrackSidebarWidth = width;
        resized();
        repaint();
    };
    trackSidebarDivider.onFinish = [this] { saveTrackSidebarWidth(); };
    trackSidebarDivider.onReset = [this] {
        preferredTrackSidebarWidth = AppPreferences::defaultTrackSidebarWidth;
        resized();
        repaint();
        saveTrackSidebarWidth();
    };

    applyColourScheme();
    const auto savedPlayback = juce::parseXML(appPreferences.playbackSetup);
    const auto error = devices.initialise(0, 2, savedPlayback.get(), true);
    const auto captureError = devices.configureCapture(appPreferences.enabledInputs);
    devices.addChangeListener(this);
    updateOutputDeviceLabel();
    devices.addAudioCallback(&session);
    devices.addAudioCallback(&looperSession);
    devices.addMidiInputDeviceCallback({}, this);
    midiCatalog = juce::MidiInput::getAvailableDevices();
    configureMidiSurface();
    inputPlaybackGeneration = session.playbackGeneration();
    inputCatalog = captureDevices.scan(devices.getCurrentAudioDevice());
    setStatus(error.isEmpty() ? "Double-click a track to cycle its height. Press F2 to rename the selected track."
                              : trf("Audio output unavailable: {0}", {tr(error)}));
    if (captureError.isNotEmpty())
        setStatus(trf("Could not enable input on the playback device. {0}", {tr(captureError)}));
    if (!oscControl.configure(appPreferences.remote))
        setStatus("Could not open the configured OSC port. Check Remote Control settings.");
    refreshDirty();
    updateControls();
    updatePerformance();
    updateShortcutTooltips();
    startTimerHz(30);
}

Editor::~Editor()
{
    playbackFrames.reset();
    consoleWindow.reset();
    headers.removeMouseListener(this);
    timeline.removeMouseListener(this);
    effectsRack.clearDisplayedDevices();
    computerKeyboard.releaseAll();
    computerKeyboard.send = {};
    cancelMixAnalysis();
    if (analysisPreviewCancel) analysisPreviewCancel->store(true);
    for (auto& [channel, job] : analyzerJobs)
        if (job.cancelled) job.cancelled->store(true);
    editorClosing = true;
    if (projectOpenJob) projectOpenJob->cancelled.store(true, std::memory_order_relaxed);
    if (exportJob) exportJob->cancelled.store(true, std::memory_order_relaxed);
    if (stemSeparationCancel) stemSeparationCancel->store(true, std::memory_order_relaxed);
    stemWindow.reset();
    if (autoScoreCancel) autoScoreCancel->store(true, std::memory_order_relaxed);
    guitarTabLanes.clear();
    guitarTabWorkers.reset();
    looperEditCancelled.store(true, std::memory_order_relaxed);
    if (looperEditThread.joinable()) looperEditThread.join();
    if (takeFinishThread.joinable()) takeFinishThread.join();
    if (looperFinishThread.joinable()) looperFinishThread.join();
    if (projectOpenThread.joinable()) projectOpenThread.join();
    if (recoveryThread.joinable()) recoveryThread.join();
    finishRecoverySave();
    if (looperSettingsWindow)
        looperSettingsWindow->closeButtonPressed();
    if (auto* hub = startHubWindow.getComponent())
    {
        hub->clearContentComponent();
        hub->exitModalState(0);
    }
    if (auto* settings = preferencesWindow.getComponent())
    {
        settings->clearContentComponent();
        settings->exitModalState(0);
    }
    devices.removeChangeListener(this);
    outputVolume.setLookAndFeel(nullptr);
    saveOutputVolume();
    chooser.reset();
    filePreview.reset();
    if (exportThread.joinable()) exportThread.join();
    if (drummerJob)
        drummerJob->cancelled.store(true, std::memory_order_relaxed);
    if (drummerThread.joinable())
        drummerThread.join();
    if (bounceJob)
        bounceJob->cancelled.store(true, std::memory_order_relaxed);
    if (bounceThread.joinable())
        bounceThread.join();
    devices.removeMidiInputDeviceCallback({}, this);
    devices.removeAudioCallback(&session);
    devices.removeAudioCallback(&looperSession);
    releaseAutoLooperInput();
    stopMonitoring();
}
}
