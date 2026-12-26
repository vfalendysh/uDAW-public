#include "Editor.h"
#include "../PluginManagerView.h"
#include "../ProjectExchange.h"
#include "../../Inserts/BuiltIn/ModularSynth.h"
#include "../Application/AboutView.h"
#include "../Application/SoftwareUpdates.h"

namespace studio::app
{
namespace
{
// Documentation ships next to uDAW.exe (docs/*.md and CHANGELOG.md).
bool openPackagedFile(const juce::String& relativePath)
{
    const auto file = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile(relativePath);
    return file.existsAsFile() && juce::URL(file).launchInDefaultBrowser();
}
}

void Editor::runCommand(int command)
{
    command = contextualEditCommand(command);
    if (const auto kind = TrackHeader::menuToggle(command))
    {
        if (!enabledCommand(command)) return;
        auto& header = masterSelected ? masterHeader : *trackHeaders[static_cast<size_t>(timeline.selectedTrack)];
        header.invokeMenuToggle(*kind);
        return;
    }
    if (isAutomationLaneCommand(command))
    {
        runAutomationLaneCommand(command);
        return;
    }
    switch (command)
    {
        case fileStartHub: showStartHub(); break;
        case fileNewProject: showNewProject(); break;
        case fileInitialSetup: showInitialSetup(); break;
        case fileNewTemplate: chooseProjectTemplate(); break;
        case fileProjectBrowser: showProjectBrowser(); break;
        case fileOpen: chooseProjectToOpen(); break;
        case fileOpenWithoutPlugins: chooseProjectToOpen(true); break;
        case fileSave: saveProject(); break;
        case fileSaveAs: saveProject({}, true); break;
        case filePortableCopy: savePortableCopy(); break;
        case fileSaveTemplate: saveProjectTemplate(); break;
        case fileProjectSettings: showProjectSettings(); break;
        case fileInitializeEnvironment: showWorkspaceOptions(); break;
        case fileImport: chooseImportAudio(); break;
        case fileImportTracks: chooseTrackImport(); break;
        case fileImportDawProject: chooseProjectExchange(false, projectExchange::Format::dawproject); break;
        case fileImportAaf: chooseProjectExchange(false, projectExchange::Format::aaf); break;
        case fileImportOtio: chooseProjectExchange(false, projectExchange::Format::otio); break;
        case fileImportArdour: chooseProjectExchange(false, projectExchange::Format::ardour); break;
        case fileExportDawProject: chooseProjectExchange(true, projectExchange::Format::dawproject); break;
        case fileExportAaf: chooseProjectExchange(true, projectExchange::Format::aaf); break;
        case fileExportOtio: chooseProjectExchange(true, projectExchange::Format::otio); break;
        case fileExportArdour: chooseProjectExchange(true, projectExchange::Format::ardour); break;
        case trackRhythmLoops: showRhythmLoops(); break;
        case trackPatches: showTrackPatches(); break;
        case trackSavePatch: showSaveTrackPatch(); break;
        case trackCopyPatch: copyTrackPatch(); break;
        case trackPastePatch: pasteTrackPatch(); break;
        case trackSampler: showSampler(); break;
        case trackDrumPads: showSamplerPads(); break;
        case editSendToSampler: sendClipToSampler(); break;
        case trackGuitarRig: showGuitarRig(); break;
        case trackPatchMacros: showPatchMacros(); break;
        case trackHostMacros: showHostMacros(); break;
        case trackHostModulation: showHostModulation(); break;
        case trackGenerateDrummer: showMidiGenerator(false); break;
        case trackGenerateBass: showMidiGenerator(true); break;
        case trackCleanMidi: showMidiCleanup(); break;
        case trackMidiRandomizer: showMidiRandomizer(); break;
        case trackGeneratePiano: showAutoPiano(); break;
        case trackInstrumentAutomation: showInstrumentAutomation(); break;
        case trackDetectChords: showChordDetection(); break;
        case fileImportMidi: chooseMidiFile(false); break;
        case fileExportMidi: chooseMidiFile(true); break;
        case fileExport: showExportSettings(); break;
        case fileExportStems: showExportSettings(true); break;
        case fileRenderQueue: showRenderQueue(); break;
        case trackExportWav: showExportSettings(true, true); break;
        case trackExportMidi: exportSelectedTrackMidi(); break;
        case fileQuit: requestQuit(); break;
        case editUndo: stepHistory(false); break;
        case editRedo: stepHistory(true); break;
        case editRangeTool:
            timeline.rangeTool = !timeline.rangeTool;
            timeline.trimTool = Timeline::AudioTrimTool::select;
            timeline.setMouseCursor(timeline.rangeTool ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
            break;
        case editTrimSelect: case editTrimSlip: case editTrimRoll: case editTrimStretch: case editTrimCrossfade: case editTrimGain:
            timeline.rangeTool = false;
            timeline.trimTool = static_cast<Timeline::AudioTrimTool>(command - editTrimSelect);
            timeline.setMouseCursor(command == editTrimSelect ? juce::MouseCursor::NormalCursor : juce::MouseCursor::CrosshairCursor);
            timeline.repaint();
            if (command == editTrimGain) setStatus("Click or drag to set clip gain. Right-click a point to remove it.");
            break;
        case editHealSplit: healSplit(); break;
        case editAutoCrossfade: timeline.autoCrossfade = !timeline.autoCrossfade; break;
        case editZeroCrossingSnap:
            timeline.zeroCrossingSnap = !timeline.zeroCrossingSnap;
            ++editingViewRevision;
            refreshDirty();
            timeline.repaint();
            break;
        case editBatchFades: showBatchFades(); break;
        case editCompTransition: showCompTransition(); break;
        case editAudioLoop: showAudioLoop(); break;
        case editDisableAudioLoop: disableAudioLoop(); break;
        case editBakeAudioLoop:
        {
            const auto project = session.arrangement();
            renderAudioEdit("Baking audio loop...", [bpm = project.bpm, meter = project.signature, map = project.tempoChanges](Clip& clip, int64_t budget) {
                return Session::bakeAudioLoop(clip, budget, {bpm, meter, map});
            });
            break;
        }
        case editLoopTempo: showLoopTempo(); break;
        case editLoopFree: setLoopTempo(0); break;
        case editNormalizeClipPeak: showNormalizeClipPeak(); break;
        case editCopyClipProperties: copyClipProperties(); break;
        case editPasteClipProperties: pasteClipProperties(); break;
        case editGroupClips: case editUngroupClips: groupClips(command == editGroupClips); break;
        case editClipUnlock: case editClipLockPosition: case editClipLockAll:
            if (session.setClipEditLocks(timeline.selection(), timeline.midiSelection(), static_cast<EditLock>(command - editClipUnlock)))
                midiEdited();
            break;
        case editSuspendGroups:
            timeline.suspendClipGroups = !timeline.suspendClipGroups;
            if (timeline.suspendClipGroups && timeline.selectedMidi)
                timeline.selectMidi(*timeline.selectedMidi, timeline.selectedTrack);
            else if (timeline.suspendClipGroups && timeline.selected >= 0)
                timeline.select(timeline.selected, timeline.selectedTrack);
            break;
        case editClearTrackRange: timeline.clearEditRange(); updateControls(); break;
        case editCutRange: applyTrackRange(Session::RangeEdit::cut); break;
        case editMoveTrackRange: applyTrackRange(Session::RangeEdit::move); break;
        case editBounceDryRange: case editBounceProcessedRange: bounceRange(command == editBounceProcessedRange); break;
        case editCutClips: cutClipSelection(); break;
        case editMidiEventList: if (timeline.selectedMidi) showMidiEventList(*timeline.selectedMidi); break;
        case editTrimRange: applyTrackRange(Session::RangeEdit::trim); break;
        case editSilenceRange: applyTrackRange(Session::RangeEdit::silence); break;
        case editCopyClip:
            if (timeline.hasEditRange()) applyTrackRange(Session::RangeEdit::copy);
            else copyClip();
            break;
        case editSelectTrackClips: timeline.selectTrackClips(); break;
        case editSelectAll: timeline.selectAllClips(); break;
        case editPaste: paste(); break;
        case editSplit:
            if (timeline.hasEditRange()) applyTrackRange(Session::RangeEdit::split);
            else editClip(true);
            break;
        case editDuplicate: editClip(false); break;
        case editRepeatAudio: repeatAudioClip(); break;
        case editStretchAudio: showAudioStretch(); break;
        case editRenameRegion: renameAudioRegion(); break;
        case editReverseRegion: renderAudioEdit("Reversing audio...", Session::renderReversedClip); break;
        case editPreviewReverse: previewReverse(); break;
        case editTransposeAudio: showAudioTranspose(); break;
        case editPitchCorrection: showPitchCorrection(); break;
        case editPitchDetail: showPitchDetail(); break;
        case editWarpMarkers: showWarpMarkers(); break;
        case editPerformanceTempo: showPerformanceTempo(); break;
        case editClipProcessHistory: showClipProcessHistory(); break;
        case editNotePitch: showNotePitch(); break;
        case editAlignTakes: showTakeAlignment(); break;
        case editRemoveSilence: showRemoveSilence(); break;
        case editSliceTransients: showSliceTransients(); break;
        case editRepairWaveform: repairWaveform(); break;
        case editRepairSpectrum: showSpectralRepair(); break;
        case editTrackToMidi: showAudioToMidi(timeline.selectedTrack); break;
        case trackGuitarTabs:
            if (enabledCommand(command)) toggleGuitarTabs(timeline.selectedTrack);
            break;
        case trackMusicScore:
            if (enabledCommand(command)) toggleMusicScore(timeline.selectedTrack);
            break;
        case editAudioToMidi: showAudioToMidi(); break;
        case editSeparateStems: showStemSeparation(); break;
        case trackAutoScore: generateAutoScore(timeline.selectedTrack); break;
        case trackShowAutoScore: case trackRemoveAutoScore:
            if (const auto track = selectedTrackData(); track && track->autoScore)
            {
                const auto changed = command == trackShowAutoScore
                    ? session.setAutoScoreVisible(track->id, !track->autoScoreVisible)
                    : session.setAutoScore(track->id, {}, session.revision());
                if (changed) midiEdited();
            }
            break;
        case editRecordingCleanup: showRecordingCleanup(); break;
        case editRestoreSpectralSource: restoreSpectralSource(); break;
        case editSelectionEffects: showSelectionEffects(); break;
        case editWaveformEditor: showWaveformEditor(timeline.selected); break;
        case editQuantizeAudio: showAudioQuantize(false); break;
        case editQuantizeLinked: showLinkedQuantize(); break;
        case editMatchGroove: showAudioQuantize(true); break;
        case editConsolidate: combineAudioClips(Session::ClipSequence::keepPositions); break;
        case editJoinClips: combineAudioClips(Session::ClipSequence::endToEnd); break;
        case editPackCompound: combineAudioClips(Session::ClipSequence::compound); break;
        case editUnpackCompound: unpackCompoundClip(); break;
        case trackTakePicker: showTakePicker(); break;
        case trackMerge: showMergeTracks(); break;
        case trackFollowTranspose:
            if (const auto track = selectedTrackData(); track && session.setFollowSectionTranspose(track->id, !track->followSectionTranspose))
                midiEdited();
            break;
        case editClipOverrides: showClipOverrides(juce::Desktop::getMousePosition()); break;
        case editClipTiming: showClipTiming(); break;
        case editSetClipSync: case editClearClipSync: case editSpotClipSync: editClipSync(command); break;
        case editNudgeLeft: case editNudgeRight: nudgeClips(command == editNudgeLeft ? -1 : 1); break;
        case editNudgeSample: case editNudge1Ms: case editNudge10Ms: case editNudge100Ms:
            nudgeAmount = command - editNudgeSample;
            break;
        case editMuteClip:
            if (timeline.hasEditRange())
                applyTrackRange(Session::RangeEdit::silence);
            else if (timeline.hasMixedSelection())
                editMixedSelection(Session::MixedClipEdit::mute);
            else if (auto clip = findMidiClip(timeline.selectedMidi))
            {
                const auto project = session.arrangement();
                auto selection = midiSelection(project);
                for (auto& item : selection) item.muted = !clip->muted;
                if (session.editMidiClips(std::move(selection), {}, project.revision)) midiEdited();
            }
            else
                timeline.toggleClipMute(timeline.selected, true);
            break;
        case editCrossfade: applyCrossfade(); break;
        case editRippleOff: case editRippleTrack: case editRippleAll:
            timeline.ripple = static_cast<RippleMode>(command - editRippleOff);
            setStatus(command == editRippleOff ? "Ripple editing off." :
                      command == editRippleTrack ? "Ripple editing on the edited track." : "Ripple editing across tracks.");
            break;
        case editDelete:
            if (timeline.hasEditRange()) applyTrackRange(Session::RangeEdit::remove);
            else removeClip();
            break;
        case editReplaceAudio: chooseClipReplacement(); break;
        case editReverseReverb: showReverseReverb(); break;
        case editBatchSample: chooseBatchSample(); break;
        case editAttachClip: case editAttachTrack: case editAttachStart: attachClip(command); break;
        case appSettings: showAppSettings(); break;
        case appPluginManager:
            launchSettingsDialog(std::make_unique<PluginManagerView>(pluginCatalog), *this, tr("Manage Plug-ins"));
            pluginCatalog->openManager();
            break;
        case appShortcuts: showAppSettings(AppSettingsView::Page::shortcuts); break;
        case viewCommandPalette: showCommandPalette(); break;
        case appMidiControl: showMidiSurface(); break;
        case trackAdd: addTrack(); break;
        case trackAddGroup: addTrack(false, true); break;
        case trackAddMidi: addTrack(true); break;
        case trackAddSynth: addSynthTrack(); break;
        case trackAddModular:
            addSequencerTrack(ModularSynth::description(), TrackBadge::synth, "Modular sequence", 36, 4);
            break;
        case trackAddDrums: addTrack(true, false, true); break;
        case trackOpenDrumEditor: openDrumEditor(timeline.selectedTrack); break;
        case trackRemove: removeSelectedTrack(); break;
        case trackRename: renameSelectedTrack(); break;
        case focusPreviousTrack: case focusNextTrack:
            if (!trackHeaders.empty())
            {
                const auto direction = command == focusPreviousTrack ? -1 : 1;
                selectMixerChannel(juce::jlimit(0, static_cast<int>(trackHeaders.size()) - 1, timeline.selectedTrack + direction));
            }
            break;
        case trackDuplicate: case trackDuplicateSettings: duplicateTrack(command == trackDuplicateSettings); break;
        case trackSelectAll: case trackSelectInstruments: selectProjectTracks(command == trackSelectInstruments); break;
        case trackCopy: case trackCut: copyTrackSelection(command == trackCut); break;
        case trackPasteBefore: case trackPasteAfter:
            pasteTrackSelection(command == trackPasteBefore ? TrackPastePosition::beforeSelection : TrackPastePosition::afterSelection);
            break;
        case trackMoveBlock: chooseTrackMoveDestination(); break;
        case trackCopyComp: case trackCopyCompRange:
            duplicateTrack(false, command == trackCopyCompRange ? std::optional{bar.range} : std::optional{TimeRange{}});
            break;
        case trackFlattenComp: confirmFlattenComp(); break;
        case trackCreateFolder: createTrackFolder(); break;
        case trackAlternativesCommand: showTrackAlternatives(); break;
        case trackLinkedComps: showLinkedComps(); break;
        case trackUnlock: case trackLockPosition: case trackLockAll:
            if (session.setTrackEditLocks(timeline.trackSelection(), static_cast<EditLock>(command - trackUnlock)))
                midiEdited();
            break;
        case trackHide:
            timeline.hideTracks(timeline.trackSelection());
            closePianoRoll();
            timeline.select(-1);
            fitTimeline();
            break;
        case viewShowAllTracks:
            timeline.showAllTracks();
            fitTimeline();
            updateControls();
            rememberProjectPanels();
            break;
        case trackAnalysisCommand:
            if (masterSelected || timeline.selectedTrack < 0) toggleAnalysis(juce::Uuid::null());
            else if (timeline.selectedTrack < timeline.trackCount()) toggleAnalysis(timeline.trackId(timeline.selectedTrack));
            break;
        case viewBarTimes: toggleDisplayOption(&AppPreferences::Settings::showTimeInBars); break;
        case viewTimeBar: toggleDisplayOption(&AppPreferences::Settings::showTransportTimeBar); break;
        case viewGridOverTracks: toggleDisplayOption(&AppPreferences::Settings::gridOverTracks); break;
        case viewSmallTrackIcons: toggleDisplayOption(&AppPreferences::Settings::smallTrackIcons); break;
        case viewShowAutomation: case viewHideAutomation:
            if (session.setAllAutomationVisible(timeline.automationVisibility(), command == viewShowAutomation)) midiEdited();
            break;
        case viewCompactAutomation: case viewExpandAutomation:
            if (session.setAutomationLanesCompact(timeline.automationVisibility(), command == viewCompactAutomation)) midiEdited();
            break;
        case viewAnalyzerOverview:
            appPreferences.showAnalyzerOverview = !songOverview.isVisible();
            songOverview.setVisible(appPreferences.showAnalyzerOverview);
            trackQuickActions.back().setToggleState(songOverview.isVisible(), juce::dontSendNotification);
            if (!preferences.saveAnalyzerOverview(appPreferences.showAnalyzerOverview))
                setStatus("Could not save settings.");
            resized();
            repaint();
            break;
        case viewArrangementNavigator:
            if (!arrangementNavigator.isVisible())
            {
                setAssistantVisible(false);
                setProjectHistoryVisible(false);
                arrangementNavigator.setVisible(true);
            }
            else arrangementNavigator.setVisible(false);
            resized();
            repaint();
            break;
        case trackSplitStereoKeep: case trackSplitStereoReplace: splitStereoTrack(command == trackSplitStereoKeep); break;
        case trackSuperCompact: setTrackViewHeight(timeline.selectedTrack, superCompactTrackHeight); break;
        case trackCompact: setTrackViewHeight(timeline.selectedTrack, compactTrackHeight); break;
        case trackNormal: setTrackViewHeight(timeline.selectedTrack, collapsedTrackHeight); break;
        case trackExpand:
            if (!checkedCommand(trackExpand)) setTrackViewHeight(timeline.selectedTrack, timeline.expandedHeight);
            break;
        case trackSettings: showTrackSettings(masterSelected ? -1 : timeline.selectedTrack); break;
        case trackToggleRoll: toggleTrackPianoRoll(timeline.selectedTrack); break;
        case trackSelectInstrument: chooseTrackInstrument(timeline.selectedTrack); break;
        case trackEditInstrument: editTrackInstrument(timeline.selectedTrack); break;
        case trackVcaGroups:
            if (const auto track = selectedTrackData()) showVcaGroups(track->id);
            break;
        case trackPin: togglePinnedTracks(timeline.trackSelection()); break;
        case editAuditionCompSource:
        {
            if (const auto clip = findMidiClip(timeline.selectedMidi); clip && clip->takeLane == 0 && clip->compSource)
                showTakePicker(clip->compSource, clip->length);
            else
            {
                const auto clips = session.snapshot();
                if (juce::isPositiveAndBelow(timeline.selected, clips.size()))
                {
                    const auto& audio = clips[static_cast<size_t>(timeline.selected)];
                    if (audio.lane == 0 && audio.compSource) showTakePicker(audio.compSource, audio.duration());
                }
            }
            break;
        }
        case trackLinkedEditing: showLinkedTracks(); break;
        case trackAppendAudio: chooseAudioToAppend(); break;
        case trackMoveUp: moveSelectedTrack(-1); break;
        case trackMoveDown: moveSelectedTrack(1); break;
        case trackTakeLanes: toggleInlineTakes(timeline.selectedTrack); break;
        case trackAuditionTake: auditionSelectedTake(); break;
        case trackCompTake: case trackCompRange: commitSelectedTake(command == trackCompRange); break;
        case trackAutoHide: case trackAutoShow:
        {
            const auto track = timeline.selectedTrack;
            const auto visible = command == trackAutoShow ? timeline.existingAutomationLanes(track) : 0u;
            if (session.setAutomationVisibility(track, visible, timeline.automationVisibility(track))) midiEdited();
            break;
        }
        case trackFreeze: toggleFreeze(); break;
        case trackBounce: case trackBounceKeep: startBounce(command == trackBounce); break;
        case trackColourCommand: chooseTrackColour(); break;
        case transportPlay: togglePlayback(); break;
        case transportStop: stop.triggerClick(); break;
        case transportRecord: toggleRecording(); break;
        case transportRetryTake: retryTake(); break;
        case transportRecordReady: showRecordReady(); break;
        case transportLowLatency:
        {
            const auto enabled = session.getMonitorDelayBudget() < 0;
            session.setMonitorDelayBudget(enabled ? lowLatencyMs : -1);
            updateOutputTooltip();
            setStatus(enabled ? "Low-latency monitoring on." : "Low-latency monitoring off.");
            break;
        }
        case transportLowLatencySettings: showLowLatencySettings(); break;
        case transportCaptureMidi:
            if (const auto captured = session.captureRecentMidi())
            {
                timeline.selectMidi(*captured, timeline.selectedTrack);
                midiEdited();
                setStatus("Captured recent MIDI.");
            }
            else setStatus("Play a MIDI phrase on the selected instrument track first.");
            break;
        case transportCaptureAudio:
        {
            std::vector<int> clips;
            if (const auto error = session.captureRecentAudio(clips); error.isNotEmpty())
                setStatus(error);
            else
            {
                timeline.selectMany(clips, session.snapshot()[static_cast<size_t>(clips.front())].track);
                midiEdited();
                setStatus("Captured recent dry audio.");
            }
            break;
        }
        case transportLooper: toggleRecording(true); break;
        case transportWriteFaders:
            session.setFaderWrite(!session.faderWriteEnabled());
            updateControls();
            setStatus(session.faderWriteEnabled() ? "Play and move a track gain fader to record automation." : "Fader recording off.");
            break;
        case transportWriteDeviceTouch:
            session.setDeviceTouchWrite(!session.deviceTouchWriteEnabled());
            midiEdited();
            setStatus(session.deviceTouchWriteEnabled() ? "During playback, touch a device control to write automation." : "Device touch write off.");
            break;
        case editAutomationFollowsClips:
            session.setAutomationFollowsClips(!session.automationFollowsClips());
            updateControls();
            setStatus(session.automationFollowsClips() ? "Automation follows clip moves and copies on compatible tracks." : "Automation follows clips off.");
            break;
        case transportBack: jump(-1); break;
        case transportForward: jump(1); break;
        case transportLoop:
            session.setLoopEnabled(!session.loopEnabled());
            updateControls();
            setStatus(bar.looping ? "Loop on. Record in the range to capture multiple takes." : "Loop off.");
            break;
        case transportPunch:
            session.setPunchEnabled(!session.punchEnabled());
            updateControls();
            setStatus(bar.punching ? "Punch-in on for the ruler range." : "Punch-in off.");
            break;
        case rulerMarker: editMarker({{}, session.position(), std::nullopt}); break;
        case rulerNamedRange: editMarker({{}, bar.range.start, bar.range.end}); break;
        case rulerJump: showRulerMenu(session.position(), -1); break;
        case rulerClearRange: changeRange({}); break;
        case rulerCopyTime: editTimelineTime(Session::TimeEdit::copy); break;
        case rulerCutTime: editTimelineTime(Session::TimeEdit::cut); break;
        case rulerRemoveTime: editTimelineTime(Session::TimeEdit::remove); break;
        case rulerDuplicateTime: editTimelineTime(Session::TimeEdit::duplicate); break;
        case rulerPasteTime:
            if (timeClipboard)
                finishTimeEdit(session.pasteTime(*timeClipboard, timeline.snapTime(session.position())));
            break;
        case rulerSaveReusableSection: saveReusableSection(bar.range); break;
        case rulerPasteReusableSection: pasteReusableSection(); break;
        case rulerInsertGap:
        {
            const auto error = session.insertGap(bar.range);
            if (error.isEmpty())
            {
                timeline.select(-1, timeline.selectedTrack);
                midiEdited();
            }
            setStatus(error.isEmpty() ? "Inserted timeline gap." : error);
            break;
        }
        case viewMixer: showMixer(); break;
        case viewMixingConsole: toggleMixingConsole(); break;
        case viewEditingViews: showEditingViews(); break;
        case viewRecordWorkspace: case viewEditWorkspace: case viewMixWorkspace: case viewInstrumentWorkspace:
        {
            const auto instruments = command == viewInstrumentWorkspace;
            setAssistantVisible(false);
            setProjectHistoryVisible(false);
            arrangementNavigator.setVisible(command == viewEditWorkspace || instruments);
            setMixerVisible(command == viewMixWorkspace);
            if (command == viewRecordWorkspace && effectsRack.docked()) setDeviceDockVisible(false);
            if (instruments)
            {
                const auto track = selectedTrackData();
                if (track && track->isMidi)
                    openPianoRoll(timeline.selectedTrack, {}, session.position());
            }
            else
                closePianoRoll();
            resized();
            repaint();
            break;
        }
        case viewLevelMeters: showLevelMeters(); break;
        case viewReferenceComparison: showReferenceComparison(); break;
        case viewRefineMix: refineMix(); break;
        case viewPluginLibrary: showPluginLibrary(); break;
        case viewVirtualKeyboard: toggleVirtualKeyboard(); break;
        case viewEffectsRack:
        {
            const auto wasDocked = effectsRack.docked();
            const auto show = wasDocked || !effectsRack.isVisible();
            effectsRack.setDockMode(false);
            effectsRack.setVisible(show);
            if (show) updateEffectsRack(session.arrangement());
            resized();
            repaint();
            if (wasDocked) rememberProjectPanels();
            break;
        }
        case viewDeviceDock:
            setDeviceDockVisible(!effectsRack.docked());
            rememberProjectPanels();
            break;
        case viewSignalPath: showSignalPath(); break;
        case viewRoutingMatrix: showRoutingMatrix(); break;
        case viewCueMixes: showCueMixes(); break;
        case viewHardwareInsert: showHardwareInsert(); break;
        case viewOutputControl: showOutputControl(); break;
        case viewTuner: showTuner(); break;
        case viewGuitarHarmony: showGuitarHarmony(); break;
        case viewSongSections: showSongSections(); break;
        case viewSceneLauncher: showSceneLauncher(); break;
        case viewClipLauncher: showClipLauncher(); break;
        case viewAutoLooper: showAutoLooper(); break;
        case viewAssistant: showAssistant(); break;
        case viewProjectHistory: showProjectHistory(); break;
        case viewChordTrack:
            chordLane.setVisible(!chordLane.isVisible());
            resized();
            updateControls();
            rememberProjectPanels();
            break;
        case viewOverrideTrack:
            overrideLane.setVisible(!overrideLane.isVisible());
            resized();
            updateControls();
            rememberProjectPanels();
            break;
        case fileRecover: offerRecovery(false); break;
        case viewFollow:
            followButton.setToggleState(!followButton.getToggleState(), juce::dontSendNotification);
            followPlayhead();
            break;
        case viewZoomIn: zoom(1); break;
        case viewZoomOut: zoom(-1); break;
        case viewSuperCompactTracks: setAllTrackViewHeights(TrackHeightAction::superCompact); break;
        case viewCompactTracks: setAllTrackViewHeights(TrackHeightAction::compact); break;
        case viewOptimalTrackHeights: setAllTrackViewHeights(TrackHeightAction::standard); break;
        case viewExpandTracks: setAllTrackViewHeights(TrackHeightAction::expanded); break;
        case viewFullScreen: if (onToggleFullScreen) onToggleFullScreen(); break;
        case helpUserGuide:
            if (!openPackagedFile("docs/getting-started.md")) setStatus("Could not open the user guide in the docs folder next to uDAW.");
            break;
        case helpReleaseNotes:
            if (!openPackagedFile("CHANGELOG.md")) setStatus("Could not open the release notes next to uDAW.");
            break;
#if JUCE_WINDOWS
        case helpSoftwareUpdates: showSoftwareUpdates(*this, appPreferences.language); break;
#endif
        case helpAbout:
        {
            juce::DialogWindow::LaunchOptions options;
            options.dialogTitle = tr("About uDAW");
            options.dialogBackgroundColour = panel;
            options.content.setOwned(new AboutView());
            options.componentToCentreAround = this;
            options.useNativeTitleBar = true;
            options.escapeKeyTriggersCloseButton = true;
            options.resizable = false;
            options.launchAsync();
            break;
        }
    }
}
}
