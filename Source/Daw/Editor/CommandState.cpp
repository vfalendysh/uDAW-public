#include "Editor.h"
#include "ConsoleHost.h"
#include "../StemSeparation.h"
#include "../MidiCleanup.h"
#include "../GuitarTabSource.h"
#include "../EditLockChecks.h"

namespace studio::app
{
bool Editor::enabledCommand(int command)
{
    command = contextualEditCommand(command);
    if (isAutomationLaneCommand(command))
        return automationLaneCommandEnabled(command, masterSelected ? Session::masterAutomationRow : timeline.selectedTrack);
    if (const auto kind = TrackHeader::menuToggle(command))
    {
        if (projectOpenJob) return false;
        if (masterSelected) return command == trackMute && masterHeader.menuToggleEnabled(*kind);
        const auto index = timeline.selectedTrack;
        if (!juce::isPositiveAndBelow(index, static_cast<int>(trackHeaders.size()))) return false;
        if (command == trackMonitor || command == trackArm)
        {
            const auto track = selectedTrackData();
            if (!track || track->isGroup || (command == trackMonitor && !track->acceptsAudio())) return false;
        }
        return trackHeaders[static_cast<size_t>(index)]->menuToggleEnabled(*kind);
    }
    if (timeline.hasMixedSelection())
    {
        switch (command)
        {
            case editSplit: case editGroupClips: case editUngroupClips: case editMidiEventList: return false;
            case editCutClips: case editDelete: case editNudgeLeft: case editNudgeRight: case editMuteClip:
                return mixedSelectionEditable(command != editMuteClip);
            case editDuplicate: return !session.hasRecording();
            default: break;
        }
    }
    if (projectOpenJob) return false;
    const auto taking = takeFinishThread.joinable() || session.hasRecording();
    switch (command)
    {
        case transportWriteDeviceTouch: case editAutomationFollowsClips: return !taking;
        case viewCommandPalette: return !isCurrentlyBlockedByAnotherModalComponent();
        case fileStartHub:
            return !taking && !confirming && !chooser && !startHubWindow &&
                   !isCurrentlyBlockedByAnotherModalComponent();
        case fileNewProject: case fileNewTemplate:
            return !taking && !confirming && chooser == nullptr && newProjectWindow == nullptr;
        case fileProjectBrowser:
            return !taking && !confirming && chooser == nullptr && projectBrowserWindow == nullptr;
        case fileInitializeEnvironment:
            return !taking && !confirming && chooser == nullptr && !workspaceWindow;
        case fileInitialSetup:
            return !taking && !confirming && chooser == nullptr && !initialSetupWindow &&
                   !isCurrentlyBlockedByAnotherModalComponent();
        case trackRhythmLoops:
            return !taking && !confirming && chooser == nullptr && (!rhythmLoopWindow || !rhythmLoopWindow->isVisible());
        case trackPatches: case trackSavePatch: case trackCopyPatch: case trackPastePatch:
            if (const auto track = selectedTrackData())
                return canUseTrackPatches(*track) && (command != trackPastePatch || trackPatchClipboard.has_value());
            return false;
        case trackHostMacros: return !taking && !chooser && !confirming && selectedTrackData().has_value();
        case trackHostModulation: return !taking && !chooser && !confirming && !isCurrentlyBlockedByAnotherModalComponent();
        case trackSampler: case trackDrumPads: case trackGuitarRig: case trackPatchMacros:
            if (const auto track = selectedTrackData(); track && !track->isGroup && !track->frozen)
                return !taking && ((command != trackSampler && command != trackDrumPads) ||
                    (track->isMidi && track->editLock == EditLock::none)) &&
                       (command != trackGuitarRig || track->guitarRig.has_value());
            return false;
        case trackOpenDrumEditor:
            if (const auto track = selectedTrackData()) return !taking && track->drumKit;
            return false;
        case trackCleanMidi:
            if (const auto track = selectedTrackData())
                return !taking && !projectOpenJob && cleanup::available(*track) &&
                       (!midiGeneratorWindow || !midiGeneratorWindow->isShowing()) &&
                       (!settingsWindow || !settingsWindow->isShowing());
            return false;
        case trackGenerateDrummer: case trackGenerateBass: case trackGeneratePiano: case trackMidiRandomizer:
            if (const auto track = selectedTrackData())
                return !taking && (!midiGeneratorWindow || !midiGeneratorWindow->isShowing()) &&
                       (!settingsWindow || !settingsWindow->isShowing()) && track->isMidi &&
                       track->editLock == EditLock::none && (command != trackGenerateDrummer || !drummerJob) &&
                       (command != trackGeneratePiano || !track->drumKit) &&
                       (command != trackMidiRandomizer || (!track->frozen && !projectOpenJob));
            return false;
        case trackDetectChords:
            return !taking && (!chordDetectionWindow || !chordDetectionWindow->isShowing()) &&
                   (!settingsWindow || !settingsWindow->isShowing()) && !session.snapshot().empty();
        case trackInstrumentAutomation:
            if (const auto track = selectedTrackData())
                return !taking && !track->frozen && track->instrument && track->instrument->live;
            return false;
        case filePortableCopy: case fileSaveTemplate:
            return !exportJob && !writingProject && !taking && !confirming && chooser == nullptr &&
                   preferencesWindow == nullptr && projectSettingsWindow == nullptr;
        case fileSave: case fileSaveAs:
            return !writingProject && !taking && !confirming && chooser == nullptr &&
                   preferencesWindow == nullptr && projectSettingsWindow == nullptr;
        case fileImportTracks:
            return !taking && !confirming && chooser == nullptr && !isCurrentlyBlockedByAnotherModalComponent();
        case fileOpen: case fileOpenWithoutPlugins:
        case fileProjectSettings: case fileImport: case fileImportMidi: case fileImportDawProject:
        case fileImportAaf: case fileImportOtio: case fileImportArdour:
        case appSettings: case appShortcuts: case appPluginManager:
            return !taking && !confirming && chooser == nullptr && preferencesWindow == nullptr && projectSettingsWindow == nullptr;
        case appMidiControl:
            return !taking && !confirming && chooser == nullptr && preferencesWindow == nullptr && surfaceWindow == nullptr;
        case fileExport: case fileExportStems: case fileRenderQueue: case trackExportWav:
            return !taking && chooser == nullptr && exportWindow == nullptr && !exportJob &&
                   (command != trackExportWav || timeline.selectedTrack >= 0) &&
                   (!session.snapshot().empty() || !session.arrangement().midiClips.empty());
        case fileExportMidi: return !taking && chooser == nullptr && !session.arrangement().midiClips.empty();
        case fileExportDawProject: case fileExportAaf: case fileExportOtio: case fileExportArdour:
            return !taking && chooser == nullptr && exportWindow == nullptr && !exportJob;
        case trackExportMidi:
        {
            const auto track = selectedTrackData();
            if (taking || chooser != nullptr || !track || !track->isMidi)
                return false;
            const auto project = session.arrangement();
            return std::any_of(project.midiClips.begin(), project.midiClips.end(), [&](const MidiClip& clip) {
                return clip.track == track->id && !clip.muted;
            });
        }
        case editUndo: return !taking && session.canUndo();
        case editRedo: return !taking && session.canRedo();
        case editRangeTool: return !taking;
        case editTrimSelect: case editTrimSlip: case editTrimRoll: case editTrimStretch: case editTrimCrossfade: case editTrimGain:
        case editAutoCrossfade: case editZeroCrossingSnap: return !taking;
        case editBatchFades: return !taking && clipEditingAllowed();
        case editNormalizeClipPeak: return !taking && !stretchBusy && clipEditingAllowed();
        case editSliceTransients:
            return !taking && !stretchBusy && timeline.selection().size() == 1 && clipEditingAllowed(true) &&
                   !session.snapshot()[static_cast<size_t>(timeline.selected)].loop;
        case editRepairWaveform: return !taking && !stretchBusy && waveformRepairTarget(session.arrangement()).has_value();
        case editRepairSpectrum: return !taking && !stretchBusy && spectralRepairTarget(session.arrangement()).has_value();
        case trackAutoScore:
            return !taking && !autoScoreCancel && hasAudioForAutoScore(session.arrangement(), timeline.selectedTrack);
        case trackShowAutoScore: case trackRemoveAutoScore:
            if (const auto track = selectedTrackData()) return !taking && !autoScoreCancel && track->autoScore != nullptr;
            return false;
        case editSendToSampler:
        {
            if (taking || stretchBusy || timeline.trackCount() >= 64 || timeline.selection().size() != 1) return false;
            const auto project = session.arrangement();
            return juce::isPositiveAndBelow(timeline.selected, project.clips.size()) &&
                   project.clips[static_cast<size_t>(timeline.selected)].validSourceBounds();
        }
        case trackGuitarTabs: case trackMusicScore:
            return !masterSelected && !taking && (checkedCommand(command) ||
                studio::guitartab::available(session.arrangement(), timeline.selectedTrack));
        case editTrackToMidi:
            return !masterSelected && !taking && !stretchBusy && timeline.trackCount() < 64 &&
                   hasAudioForAutoScore(session.arrangement(), timeline.selectedTrack);
        case editAudioToMidi: case editRecordingCleanup: case editPerformanceTempo:
            return !taking && !stretchBusy && recordingToolTarget(session.arrangement(), command == editRecordingCleanup).has_value();
        case editSeparateStems:
        {
            if (taking || stretchBusy || stemSeparationCancel || timeline.trackCount() + stemSeparation::tracksNeeded(stemSeparation::Model::four) > 64) return false;
            const auto project = session.arrangement();
            const auto target = recordingToolTarget(project, false);
            if (!target) return false;
            const auto& clip = project.clips[static_cast<size_t>(*target)];
            return stemSeparation::eligible(clip) && !project.tracks[static_cast<size_t>(clip.track)].frozen;
        }
        case editClipProcessHistory: case editNotePitch:
        {
            if (taking || stretchBusy || !clipEditingAllowed()) return false;
            const auto project = session.arrangement();
            const auto index = recordingToolTarget(project, false);
            return index && (command == editNotePitch || project.clips[static_cast<size_t>(*index)].hasProcessHistory());
        }
        case editAlignTakes:
        {
            if (taking || stretchBusy || timeline.selection().size() != 2 || !clipEditingAllowed()) return false;
            const auto clips = audioSelection(session.arrangement());
            if (clips.size() != 2) return false;
            const auto& a = clips[0].second;
            const auto& b = clips[1].second;
            return !a.loop && !b.loop && !a.compound && !b.compound && std::max(a.start, b.start) < std::min(a.end(), b.end());
        }
        case editRestoreSpectralSource:
            if (!taking && !stretchBusy && timeline.selection().size() == 1 && clipEditingAllowed())
            {
                const auto clips = session.snapshot();
                return juce::isPositiveAndBelow(timeline.selected, clips.size()) &&
                    canRestoreSpectralSource(clips[static_cast<size_t>(timeline.selected)]);
            }
            return false;
        case editCopyClipProperties: return timeline.selection().size() == 1 && timeline.selected >= 0;
        case editPasteClipProperties: return !taking && copiedClipProperties.has_value() && clipEditingAllowed();
        case editCompTransition: return !taking && clipEditingAllowed(true) && compTransitionPair(session.arrangement()).has_value();
        case editAudioLoop: return !taking && timeline.selection().size() == 1 && clipEditingAllowed();
        case editDisableAudioLoop: case editBakeAudioLoop: case editLoopTempo: case editLoopFree:
            return !taking && !stretchBusy && timeline.selection().size() == 1 && clipEditingAllowed(command == editDisableAudioLoop) &&
                   session.snapshot()[static_cast<size_t>(timeline.selected)].loop.has_value();
        case editGroupClips:
        case editUngroupClips:
            if (taking) return false;
            {
                const auto project = session.arrangement();
                const auto joining = command == editGroupClips;
                const auto grouped = [](const auto& clip) { return !clip.clipGroup.isNull(); };
                const auto midi = midiSelection(project);
                if (!midi.empty())
                    return (joining ? midi.size() > 1 : std::any_of(midi.begin(), midi.end(), grouped)) &&
                           std::none_of(midi.begin(), midi.end(), [&](const auto& clip) {
                               return studio::lockedClip(project, clip, false);
                           });
                if (!clipEditingAllowed()) return false;
                if (joining) return timeline.selection().size() > 1;
                const auto audio = audioSelection(project);
                return std::any_of(audio.begin(), audio.end(),
                    [&](const auto& item) { return grouped(item.second); });
            }
        case editSuspendGroups: return !taking;
        case editClipUnlock: case editClipLockPosition: case editClipLockAll:
            return !taking && (!timeline.selection().empty() || !timeline.midiSelection().empty());
        case trackUnlock: case trackLockPosition: case trackLockAll:
            return !taking && timeline.selectedTrack >= 0;
        case editHealSplit: return !taking && timeline.selection().size() == 2 && clipEditingAllowed();
        case viewRoutingMatrix: return !taking && timeline.trackCount() > 0;
        case viewCueMixes: return !taking;
        case viewHardwareInsert: return !taking && !projectOpenJob;
        case viewOutputControl: return !taking;
        case editClearTrackRange: case editCutRange: case editTrimRange: case editSilenceRange: case editMoveTrackRange:
            return !taking && timeline.hasEditRange();
        case editBounceDryRange: case editBounceProcessedRange:
        {
            if (taking || bounceJob || (command == editBounceDryRange && timeline.trackCount() >= 64)) return false;
            if (timeline.hasEditRange()) return true;
            const auto track = selectedTrackData();
            return bar.range.valid() && track && !track->isGroup;
        }
        case editCutClips:
        {
            const auto project = session.arrangement();
            const auto midi = midiSelection(project);
            return !taking && (clipEditingAllowed(true) || (!midi.empty() &&
                std::none_of(midi.begin(), midi.end(), [&](const auto& clip) { return studio::lockedClip(project, clip); })));
        }
        case editMidiEventList:
        {
            const auto project = session.arrangement();
            const auto clip = findMidiClip(timeline.selectedMidi);
            return !taking && clip && !studio::lockedClip(project, *clip, false);
        }
        case editCopyClip: return !taking && (timeline.hasEditRange() || timeline.selected >= 0 ||
                                               findMidiClip(timeline.selectedMidi).has_value());
        case editSelectTrackClips: return timeline.selectedTrack >= 0 && !timeline.trackHidden(timeline.selectedTrack);
        case editSelectAll: return timeline.canSelectAllClips();
        case editPaste: return !taking && (!clipboard.empty() || midiClipboard.has_value() || !rangeClipboard.empty());
        case editDuplicate:
            return !taking && (clipEditingAllowed() || findMidiClip(timeline.selectedMidi).has_value());
        case editMuteClip: case editDelete: case editSplit:
        {
            const auto position = command != editMuteClip;
            const auto project = session.arrangement();
            const auto midi = midiSelection(project);
            return !taking && (timeline.hasEditRange() || clipEditingAllowed(position) ||
                (!midi.empty() && std::none_of(midi.begin(), midi.end(), [&](const auto& clip) {
                    return studio::lockedClip(project, clip, position);
                })));
        }
        case editRepeatAudio: return !taking && timeline.selection().size() == 1 && clipEditingAllowed();
        case editStretchAudio: return !taking && !stretchBusy && timeline.selection().size() == 1 && clipEditingAllowed();
        case editRenameRegion: return !taking && timeline.selection().size() == 1 && clipEditingAllowed();
        case editReverseRegion: case editTransposeAudio: case editPitchCorrection: case editPitchDetail:
            return !taking && !stretchBusy && !timeline.selection().empty() && clipEditingAllowed();
        case editWaveformEditor:
            return !taking && !stretchBusy && timeline.selection().size() == 1 && clipEditingAllowed(false);
        case editWarpMarkers: case editPreviewReverse: case editRemoveSilence: case editSelectionEffects:
            return !taking && !stretchBusy && timeline.selection().size() == 1 && clipEditingAllowed();
        case editQuantizeAudio: return !taking && !stretchBusy && !timeline.selection().empty() && clipEditingAllowed();
        case editQuantizeLinked:
            return !taking && !stretchBusy && timeline.selection().size() == 1 && clipEditingAllowed() &&
                Session::linkedAudioClips(session.arrangement(), timeline.selected, true).size() > 1;
        case editMatchGroove: return !taking && !stretchBusy && !timeline.selection().empty() && clipEditingAllowed() && timeline.trackCount() > 1;
        case editConsolidate: return !taking && !stretchBusy && timeline.selection().size() > 1 && clipEditingAllowed();
        case editJoinClips: case editPackCompound:
        {
            const auto compound = command == editPackCompound;
            if (taking || stretchBusy || !clipEditingAllowed(compound)) return false;
            const auto selected = audioSelection(session.arrangement());
            return selected.size() > 1 && (!compound || selected.size() <= CompoundAudioClip::maxEvents) &&
                   std::all_of(selected.begin(), selected.end(), [&](const auto& item) {
                return item.second.track == selected.front().second.track && item.second.lane == selected.front().second.lane &&
                       (!compound || !item.second.compound);
            });
        }
        case editUnpackCompound:
        {
            if (taking || stretchBusy || timeline.selection().size() != 1 || !clipEditingAllowed(true)) return false;
            const auto clip = session.snapshot()[static_cast<size_t>(timeline.selected)];
            return clip.compound && !clip.loop;
        }
        case trackTakePicker: return !taking && hasManagedTakes(session.arrangement(), timeline.selectedTrack);
        case editAuditionCompSource:
        {
            if (taking) return false;
            if (const auto midi = findMidiClip(timeline.selectedMidi); midi && midi->takeLane == 0 && midi->compSource) return true;
            const auto clips = session.snapshot();
            return juce::isPositiveAndBelow(timeline.selected, clips.size()) &&
                   clips[static_cast<size_t>(timeline.selected)].lane == 0 && clips[static_cast<size_t>(timeline.selected)].compSource.has_value();
        }
        case trackMerge:
        {
            if (taking || bounceJob || timeline.trackCount() < 2 || timeline.trackCount() >= 64) return false;
            const auto project = session.arrangement();
            return std::count_if(project.tracks.begin(), project.tracks.end(), [](const Track& item) { return !item.isGroup; }) >= 2;
        }
        case trackFollowTranspose:
            if (const auto track = selectedTrackData())
                return !taking && track->isMidi;
            return false;
        case editClipOverrides: return !taking && timeline.selection().size() == 1 && clipEditingAllowed();
        case editClipTiming: return !taking && timeline.selection().size() == 1 && clipEditingAllowed();
        case editNudgeLeft: case editNudgeRight:
        {
            const auto project = session.arrangement();
            const auto midi = midiSelection(project);
            return !taking && (clipEditingAllowed(true) || (!midi.empty() &&
                std::none_of(midi.begin(), midi.end(), [&](const auto& clip) { return studio::lockedClip(project, clip); })));
        }
        case editSetClipSync: case editClearClipSync: case editSpotClipSync:
        {
            if (taking || timeline.selection().size() != 1 || !clipEditingAllowed()) return false;
            const auto clips = session.snapshot();
            if (!juce::isPositiveAndBelow(timeline.selected, static_cast<int>(clips.size()))) return false;
            const auto& clip = clips[static_cast<size_t>(timeline.selected)];
            if (clip.loop) return false;
            const auto playhead = session.position();
            if (command == editSetClipSync) return playhead >= clip.start && playhead < clip.end();
            if (command == editClearClipSync) return clip.syncPoint.has_value();
            const auto offset = clip.visibleSyncOffset();
            return offset && playhead >= *offset && playhead - *offset + clip.duration() <= Session::maxTime;
        }
        case editReverseReverb:
            return !taking && !stretchBusy && !writingProject && !bounceJob && !chooser &&
                   timeline.selection().size() == 1 && clipEditingAllowed(true);
        case editReplaceAudio: return !taking && clipEditingAllowed() && chooser == nullptr;
        case editBatchSample:
        {
            if (taking || confirming || chooser || writingProject || bounceJob || timeline.hasMixedSelection()) return false;
            const auto project = session.arrangement();
            if (!juce::isPositiveAndBelow(timeline.selected, static_cast<int>(project.clips.size()))) return false;
            const auto& clip = project.clips[static_cast<size_t>(timeline.selected)];
            const auto& track = project.tracks[static_cast<size_t>(clip.track)];
            return clip.lane != Clip::frozenLane && (project.tracks.size() < 64 ||
                   (!track.frozen && track.acceptsAudio() && !lockedClip(project, clip, false)));
        }
        case editAttachClip: case editAttachTrack: case editAttachStart:
            return !taking && clipEditingAllowed(true) &&
                   attachmentPoint(session.arrangement(), timeline.selected, command).has_value();
        case trackAdd: case trackAddMidi: case trackAddSynth: case trackAddModular: case trackAddDrums: case trackAddGroup:
            return !taking && session.arrangement().tracks.size() < 64;
        case trackRemove:
        {
            const auto project = session.arrangement();
            if (taking || timeline.selectedTrack < 0) return false;
            for (int row = 0; row < static_cast<int>(project.tracks.size()); ++row)
                if (timeline.isTrackSelected(row) && !studio::mayRemoveTrackContent(project, row)) return false;
            return true;
        }
        case trackSettings: return !taking && !settingsWindow && (masterSelected || timeline.selectedTrack >= 0);
        case trackRename: return !taking && timeline.selectedTrack >= 0;
        case trackPin: return !masterSelected && !timeline.trackSelection().empty();
        case trackVcaGroups: return !taking && !masterSelected && timeline.selectedTrack >= 0;
        case trackToggleRoll: case trackSelectInstrument: case trackEditInstrument:
            if (const auto track = selectedTrackData(); !masterSelected && track && track->isMidi)
                return command == trackToggleRoll ? !taking :
                    canChangeTrackInstrument(*track) && (command != trackEditInstrument || hasInstrumentEditor(*track));
            return false;
        case focusPreviousTrack: case focusNextTrack: return !trackHeaders.empty();
        case trackColourCommand: return !taking && (masterSelected || timeline.selectedTrack >= 0);
        case trackLinkedEditing:
            if (const auto track = selectedTrackData()) return !taking && track->acceptsAudio();
            return false;
        case trackDuplicate: case trackDuplicateSettings:
        {
            const auto selection = timeline.trackSelection();
            return !taking && !selection.empty() && trackHeaders.size() + selection.size() <= 64;
        }
        case trackSelectAll: case trackSelectInstruments:
            if (taking) return false;
            for (int row = 0; row < timeline.trackCount(); ++row)
                if (!timeline.trackHidden(row) && (command == trackSelectAll || timeline.isMidiTrack(row))) return true;
            return false;
        case trackCopy: return !taking && timeline.selectedTrack >= 0;
        case trackCut: return !confirming && enabledCommand(trackRemove);
        case trackPasteBefore: case trackPasteAfter:
            return !taking && !trackClipboard.empty() && trackHeaders.size() + trackClipboard.content.tracks.size() <= 64;
        case trackMoveBlock:
            return !taking && timeline.selectedTrack >= 0 && timeline.trackCount() > 1 &&
                   timeline.trackSelection().size() < static_cast<size_t>(timeline.trackCount());
        case trackHide: return !taking && timeline.selectedTrack >= 0 && !timeline.trackHidden(timeline.selectedTrack);
        case trackCreateFolder: return !taking && timeline.canCreateFolder();
        case trackLinkedComps:
        {
            const auto track = selectedTrackData();
            if (taking || !track || track->isGroup) return false;
            if (!track->editGroup.isNull()) return true;
            const auto project = session.arrangement();
            const auto found = project.trackAlternatives.find(track->id);
            return found != project.trackAlternatives.end() && std::any_of(found->second.stored.begin(), found->second.stored.end(),
                [](const auto& item) { return !item.compGroup.isNull(); });
        }
        case trackAlternativesCommand:
            if (const auto track = selectedTrackData()) return !taking && !track->isGroup && !track->frozen;
            return false;
        case viewClipLauncher: return !taking;
        case viewShowAllTracks: return timeline.hasHiddenTracks();
        case viewVirtualKeyboard: case viewEffectsRack: case viewDeviceDock: case viewAnalyzerOverview: case trackAnalysisCommand: case viewArrangementNavigator: return true;
        case viewReferenceComparison: return !taking && session.songLength() > 0.4;
        case viewRefineMix:
            return !taking && !activeAssistant && assistantQueue.empty() && !assistantAwaitingProjectName &&
                !projectOpenJob && !writingProject && !chooser && !confirming &&
                appPreferences.assistant.provider != ai::Provider::none && session.songLength() >= 0.4;
        case viewPluginLibrary: return !taking && !settingsWindow && !projectOpenJob;
        case viewRecordWorkspace: case viewEditWorkspace: case viewMixWorkspace: case viewInstrumentWorkspace: return !taking;
        case viewEditingViews: return !taking && !writingProject;
        case trackSplitStereoKeep: case trackSplitStereoReplace:
            return session.canSplitStereoTrack(timeline.selectedTrack, command == trackSplitStereoKeep);
        case trackAppendAudio:
        {
            const auto track = selectedTrackData();
            return !taking && track && track->acceptsAudio() && !track->frozen && track->editLock == EditLock::none && chooser == nullptr;
        }
        case trackSuperCompact: case trackCompact: case trackNormal: case trackExpand: return !taking && timeline.selectedTrack >= 0;
        case viewSuperCompactTracks: case viewCompactTracks: case viewOptimalTrackHeights: case viewExpandTracks:
        case viewShowAutomation: case viewHideAutomation: case viewCompactAutomation: case viewExpandAutomation: return !taking;
        case trackTakeLanes:
        {
            const auto track = selectedTrackData();
            if (!track || track->frozen) return false;
            const auto project = session.arrangement();
            if (track->isMidi)
                return std::any_of(project.midiClips.begin(), project.midiClips.end(), [&](const auto& clip) {
                    return clip.track == track->id && clip.takeLane > 0;
                });
            return std::any_of(project.clips.begin(), project.clips.end(), [this](const Clip& clip) {
                return clip.track == timeline.selectedTrack && clip.lane > 0;
            });
        }
        case trackCopyComp: case trackCopyCompRange:
            return !timeline.hasMultipleTracksSelected() && (command == trackCopyComp || bar.range.valid()) &&
                   session.canCopyComp(timeline.selectedTrack, command == trackCopyCompRange ? bar.range : TimeRange{});
        case trackFlattenComp:
            return !confirming && !timeline.hasMultipleTracksSelected() && session.canFlattenComp(timeline.selectedTrack);
        case trackAutoHide: return !taking && timeline.automationVisibility(timeline.selectedTrack) != 0;
        case trackAutoShow:
            return !taking && (timeline.existingAutomationLanes(timeline.selectedTrack) &
                               ~timeline.automationVisibility(timeline.selectedTrack)) != 0;
        case trackFreeze:
        {
            const auto track = selectedTrackData();
            return !taking && !exportJob && !projectOpenJob && !session.isPlaying() && track && track->acceptsAudio();
        }
        case trackBounce: case trackBounceKeep:
        {
            const auto track = selectedTrackData();
            const auto project = session.arrangement();
            return !taking && !bounceJob && track && track->isMidi && project.tracks.size() < 64 &&
                   std::any_of(project.midiClips.begin(), project.midiClips.end(), [&](const MidiClip& clip) {
                       return clip.track == track->id && !clip.muted && !clip.pattern->notes.empty();
                   });
        }
        case editCrossfade: return !taking && crossfadePair(session.arrangement()).has_value();
        case transportLoop: return !taking && (bar.range.valid() || session.loopEnabled());
        case transportWriteFaders: return !taking && !trackHeaders.empty();
        case transportPunch: return !taking && (bar.range.valid() || session.punchEnabled());
        case rulerMarker: return !taking;
        case rulerNamedRange: case rulerClearRange: case rulerInsertGap: return !taking && bar.range.valid();
        case rulerCopyTime: case rulerCutTime: case rulerRemoveTime: case rulerDuplicateTime: return !taking && bar.range.valid();
        case rulerPasteTime: return !taking && timeClipboard.has_value();
        case rulerSaveReusableSection: return !taking && chooser == nullptr && bar.range.valid();
        case rulerPasteReusableSection: return !taking && chooser == nullptr;
        case rulerJump: return !taking && !bar.markers.empty();
        case trackAuditionTake: case trackCompTake: case trackCompRange:
            return !taking && selectedTake() && (command != trackCompRange || bar.range.valid());
        case fileRecover: return !taking && !confirming && chooser == nullptr && availableRecovery().has_value();
        case trackMoveUp: case trackMoveDown:
        {
            const auto direction = command == trackMoveUp ? -1 : 1;
            if (taking) return false;
            if (masterSelected) return appPreferences.allowMasterLaneMove && timeline.masterMoveAnchor(direction).has_value();
            const auto count = timeline.trackCount();
            for (int row = 0; row < count; ++row)
                if (timeline.isTrackSelected(row) && juce::isPositiveAndBelow(row + direction, count) &&
                    !timeline.isTrackSelected(row + direction))
                    return true;
            return false;
        }
        case transportPlay: return play.isEnabled();
        case transportRecord: return record.isEnabled();
        case transportRetryTake: return !retryPosition && session.canRetryTake();
        case transportRecordReady: return !taking && !chooser && !confirming;
        case transportLowLatency: case transportLowLatencySettings: return !taking;
        case transportCaptureMidi: return !taking && session.canCaptureRecentMidi();
        case transportCaptureAudio: return !taking && session.canCaptureRecentAudio();
        case transportLooper: return record.isEnabled() && (!taking || session.isLoopOverdubbing());
        case transportBack: case transportForward: return !taking;
        default: return true;
    }
}

bool Editor::checkedCommand(int command) const
{
    if (const auto kind = TrackHeader::menuToggle(command))
    {
        if (masterSelected) return command == trackMute && masterHeader.menuToggleChecked(*kind);
        const auto index = timeline.selectedTrack;
        return juce::isPositiveAndBelow(index, static_cast<int>(trackHeaders.size())) &&
               trackHeaders[static_cast<size_t>(index)]->menuToggleChecked(*kind);
    }
    if (command == trackGuitarTabs) return !masterSelected && guitarTabsVisible(timeline.selectedTrack);
    if (command == trackMusicScore) return !masterSelected && musicScoreVisible(timeline.selectedTrack);
    if (command == trackPin)
    {
        const auto ids = timeline.trackSelection();
        return !ids.empty() && std::all_of(ids.begin(), ids.end(), [this](const auto& id) { return pinnedTrackIds.contains(id); });
    }
    if (command == trackToggleRoll || command == trackShowAutoScore || command == trackVcaGroups ||
        (command >= trackUnlock && command <= trackLockAll))
    {
        if (const auto track = selectedTrackData())
        {
            if (command == trackToggleRoll) return pianoRollOwner == track->id;
            if (command == trackShowAutoScore) return track->autoScoreVisible && static_cast<bool>(track->autoScore);
            if (command == trackVcaGroups) return vcaMembership(session.arrangement().vcaGroups, track->id).isNotEmpty();
            return static_cast<int>(track->editLock) == command - trackUnlock;
        }
        return false;
    }
    if (command >= editClipUnlock && command <= editClipLockAll)
    {
        if (timeline.hasMixedSelection()) return false;
        if (const auto midi = findMidiClip(timeline.selectedMidi))
            return static_cast<int>(midi->editLock) == command - editClipUnlock;
        const auto clips = session.snapshot();
        return juce::isPositiveAndBelow(timeline.selected, clips.size()) &&
               static_cast<int>(clips[static_cast<size_t>(timeline.selected)].editLock) == command - editClipUnlock;
    }
    if (command == editPreviewReverse) return session.isPreviewingAudio();
    if (command == trackFollowTranspose)
        if (const auto track = selectedTrackData())
            return track->followSectionTranspose;
    if ((command == trackSuperCompact || command == trackCompact || command == trackNormal) &&
        juce::isPositiveAndBelow(timeline.selectedTrack, static_cast<int>(trackHeaders.size())))
    {
        const auto height = timeline.targetTrackHeight(timeline.selectedTrack);
        if (command == trackSuperCompact) return height == superCompactTrackHeight;
        if (command == trackCompact) return height >= compactTrackHeight && height < collapsedTrackHeight;
        return height >= collapsedTrackHeight && height < minimumExpandedTrackHeight;
    }
    if (command == viewSuperCompactTracks || command == viewCompactTracks || command == viewOptimalTrackHeights || command == viewExpandTracks)
    {
        const auto matches = [command](int height) {
            if (height == superCompactTrackHeight) return command == viewSuperCompactTracks;
            if (height < collapsedTrackHeight) return command == viewCompactTracks;
            if (height < minimumExpandedTrackHeight) return command == viewOptimalTrackHeights;
            return command == viewExpandTracks;
        };
        if (!matches(masterHeight)) return false;
        const auto folderSize = command == viewSuperCompactTracks ? TrackFolder::Size::superCompact :
            command == viewCompactTracks ? TrackFolder::Size::compact : TrackFolder::Size::standard;
        if (std::any_of(timeline.folders().begin(), timeline.folders().end(),
                        [folderSize](const auto& folder) { return folder.size != folderSize; })) return false;
        for (int i = 0; i < static_cast<int>(trackHeaders.size()); ++i)
            if (!matches(timeline.targetTrackHeight(i))) return false;
        return (command != viewCompactTracks && command != viewSuperCompactTracks) || !timeline.hasExpandedAutomationLanes();
    }
    return (command == viewFollow && followButton.getToggleState()) ||
           (command >= editNudgeSample && command <= editNudge100Ms && command - editNudgeSample == nudgeAmount) ||
           (command == editRangeTool && timeline.rangeTool) ||
           (command == editAutoCrossfade && timeline.autoCrossfade) ||
           (command == editZeroCrossingSnap && timeline.zeroCrossingSnap) ||
           (command == editSuspendGroups && timeline.suspendClipGroups) ||
           (command >= editTrimSelect && command <= editTrimGain && !timeline.rangeTool &&
            command - editTrimSelect == static_cast<int>(timeline.trimTool)) ||
           (command == trackTakeLanes && timeline.showsTakes(timeline.selectedTrack)) ||
           (command == viewMixer && mixerOpen) ||
           (command == viewMixingConsole && consoleIsOpen(consoleWindow)) ||
           (command == viewLevelMeters && levelMeterWindow && levelMeterWindow->isVisible()) ||
           (command == viewSignalPath && signalPathWindow && signalPathWindow->isVisible()) ||
           (command == viewTuner && tunerWindow && tunerWindow->isVisible()) ||
           (command == viewGuitarHarmony && guitarHarmonyWindow && guitarHarmonyWindow->isVisible()) ||
           (command == viewSongSections && sectionsWindow && sectionsWindow->isVisible()) ||
           (command == viewSceneLauncher && sceneWindow && sceneWindow->isVisible()) ||
           (command == viewClipLauncher && clipLauncherWindow && clipLauncherWindow->isVisible()) ||
           (command == viewAutoLooper && autoLooperWindow && autoLooperWindow->isVisible()) ||
           (command == viewAssistant && assistant.isVisible()) ||
           (command == viewProjectHistory && projectHistory.isVisible()) ||
           (command == viewArrangementNavigator && arrangementNavigator.isVisible()) ||
           (command == viewAnalyzerOverview && songOverview.isVisible()) ||
           (command == viewBarTimes && appPreferences.showTimeInBars) ||
           (command == viewTimeBar && appPreferences.showTransportTimeBar) ||
           (command == viewGridOverTracks && appPreferences.gridOverTracks) ||
           (command == viewSmallTrackIcons && appPreferences.smallTrackIcons) ||
           (command == trackAnalysisCommand && (masterSelected || timeline.selectedTrack < 0 ? showMasterAnalysis
               : timeline.selectedTrack < timeline.trackCount() && timeline.shownAnalysis().contains(timeline.trackId(timeline.selectedTrack)))) ||
           (command == viewVirtualKeyboard && computerKeyboard.isVisible()) ||
           (command == viewEffectsRack && effectsRack.isVisible() && !effectsRack.docked()) ||
           (command == viewDeviceDock && effectsRack.docked()) ||
           (command == viewChordTrack && chordLane.isVisible()) ||
           (command == viewOverrideTrack && overrideLane.isVisible()) ||
           (command == trackExpand && timeline.isExpanded(timeline.selectedTrack)) ||
           (command == transportLoop && session.loopEnabled()) ||
           (command == transportLooper && session.isLoopOverdubbing()) ||
           (command == transportPunch && session.punchEnabled()) ||
           (command == transportLowLatency && session.getMonitorDelayBudget() >= 0) ||
           (command == transportWriteFaders && session.faderWriteEnabled()) ||
           (command == transportWriteDeviceTouch && session.deviceTouchWriteEnabled()) ||
           (command == editAutomationFollowsClips && session.automationFollowsClips()) ||
           (command >= editRippleOff && command <= editRippleAll &&
            command - editRippleOff == static_cast<int>(timeline.ripple));
}
}
