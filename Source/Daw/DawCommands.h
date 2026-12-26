#pragma once

#include "AutomationFields.h"
#include <array>
#include <utility>

namespace studio
{
enum MenuCommand
{
    fileOpen = 100, fileSaveAs, fileSave, fileProjectSettings, fileImport, fileExport, fileQuit,
    editUndo, editRedo, editCopyClip, editPaste, editSplit, editDuplicate, editMuteClip, editDelete, editReplaceAudio,
    editAttachClip, editAttachTrack, editAttachStart, appSettings,
    trackAdd, trackRemove, trackRename, trackDuplicate, trackCompact, trackNormal, trackExpand, trackSettings,
    trackAppendAudio, trackMoveUp, trackMoveDown,
    transportPlay, transportStop, transportRecord, transportBack, transportForward,
    viewFollow, viewZoomIn, viewZoomOut, viewCompactTracks, viewOptimalTrackHeights, viewExpandTracks,
    viewFullScreen, helpAbout,
    editCrossfade, editRippleOff, editRippleTrack, editRippleAll, transportLoop, transportPunch, transportWriteFaders, trackAddGroup,
    rulerMarker, rulerNamedRange, rulerJump, rulerClearRange, trackTakeLanes, trackAuditionTake,
    trackCompTake, trackCompRange, trackAutoHide, trackFreeze, viewMixer,
    fileRecover, trackColourCommand, trackAddMidi, fileImportMidi, fileExportMidi, viewChordTrack,
    trackBounce, trackBounceKeep, transportLooper, appMidiControl, viewAssistant, fileNewProject,
    viewLevelMeters, viewTuner, filePortableCopy, fileSaveTemplate, fileNewTemplate, fileProjectBrowser, trackAddSynth,
    editRepeatAudio, editStretchAudio, trackRhythmLoops, fileExportStems, trackExportWav, trackExportMidi,
    viewProjectHistory, fileOpenWithoutPlugins, rulerInsertGap, viewAutoLooper, viewOverrideTrack, editClipOverrides,
    editRenameRegion, editReverseRegion, editTransposeAudio, editPitchCorrection, editWarpMarkers, editQuantizeAudio,
    editMatchGroove, editConsolidate, trackTakePicker, trackMerge, trackFollowTranspose, editPreviewReverse,
    trackPatches, trackSampler, trackGuitarRig, trackPatchMacros, editRemoveSilence,
    transportCaptureMidi, transportCaptureAudio, transportRecordReady, editSelectionEffects, transportLowLatency, transportLowLatencySettings,
    trackLinkedEditing, editQuantizeLinked, fileImportDawProject, fileExportDawProject, viewGuitarHarmony, editJoinClips,
    trackSplitStereoKeep, trackSplitStereoReplace, editRangeTool, editCutRange, editTrimRange, editSilenceRange,
    editClearTrackRange, rulerCopyTime, rulerCutTime, rulerRemoveTime, rulerPasteTime, rulerDuplicateTime,
    editClipTiming, editSetClipSync, editClearClipSync, editSpotClipSync, editNudgeLeft, editNudgeRight,
    editNudgeSample, editNudge1Ms, editNudge10Ms, editNudge100Ms,
    editTrimSelect, editTrimSlip, editTrimRoll, editTrimStretch, editTrimCrossfade, editTrimGain, editHealSplit,
    editAutoCrossfade, editBatchFades, editCutClips, trackDuplicateSettings, trackHide, viewShowAllTracks,
    editGroupClips, editUngroupClips, editSuspendGroups, trackCreateFolder,
    editClipUnlock, editClipLockPosition, editClipLockAll, trackUnlock, trackLockPosition, trackLockAll,
    editCompTransition, trackAlternativesCommand, editAudioLoop, editDisableAudioLoop, editBakeAudioLoop,
    editLoopTempo, editLoopFree, editNormalizeClipPeak, editCopyClipProperties, editPasteClipProperties, editMidiEventList,
    rulerSaveReusableSection, rulerPasteReusableSection, viewSongSections, editSliceTransients, editRepairWaveform, editPitchDetail,
    editPackCompound, editUnpackCompound, viewSignalPath, trackCopyComp, trackCopyCompRange, trackFlattenComp,
    trackSelectAll, trackSelectInstruments, trackCopy, trackCut, trackPasteBefore, trackPasteAfter, trackMoveBlock,
    trackAutoShow, editSelectTrackClips, editMoveTrackRange, fileRenderQueue, trackGenerateDrummer, trackGenerateBass,
    trackGeneratePiano, trackDetectChords, editBounceDryRange, editBounceProcessedRange, viewRoutingMatrix, trackInstrumentAutomation,
    editRepairSpectrum, editRestoreSpectralSource, viewSceneLauncher, viewCueMixes, trackAddModular,
    editAudioToMidi, editRecordingCleanup, trackSavePatch, fileInitializeEnvironment, trackAddDrums, viewArrangementNavigator,
    viewRecordWorkspace, viewEditWorkspace, viewMixWorkspace, viewInstrumentWorkspace,
    fileImportAaf, fileImportOtio, fileImportArdour, fileExportAaf, fileExportOtio, fileExportArdour,
    trackSuperCompact, viewSuperCompactTracks, editPerformanceTempo, viewEditingViews, trackOpenDrumEditor,
    editClipProcessHistory, editNotePitch, editAlignTakes,
    transportRetryTake, trackLinkedComps, editAuditionCompSource, trackCopyPatch, trackPastePatch,
    trackAutoScore, trackShowAutoScore, trackRemoveAutoScore, editWaveformEditor, viewOutputControl,
    editCutSelection, editCopySelection, editPasteSelection, editDuplicateSelection, editDeleteSelection,
    appShortcuts, focusPreviousTrack, focusNextTrack,
    automationLaneCommandBase,
    viewCommandPalette = automationLaneCommandBase + 4 * static_cast<int>(automationLaneCount),
    fileInitialSetup, appPluginManager, viewAnalyzerOverview, viewReferenceComparison, viewEffectsRack, viewPluginLibrary, editSeparateStems, viewRefineMix,
    trackAnalysisCommand, viewBarTimes, viewTimeBar, viewGridOverTracks,
    viewShowAutomation, viewHideAutomation, viewCompactAutomation, viewExpandAutomation, viewSmallTrackIcons, editSendToSampler, editBatchSample, editReverseReverb, editZeroCrossingSnap, fileStartHub, viewClipLauncher, viewVirtualKeyboard, trackDrumPads, trackHostMacros, transportWriteDeviceTouch, editAutomationFollowsClips, viewDeviceDock, trackHostModulation, fileImportTracks, viewHardwareInsert, editSelectAll, helpUserGuide, helpShortcuts, helpReleaseNotes, editTrackToMidi, trackMidiRandomizer, helpSoftwareUpdates, trackCleanMidi, viewMixingConsole,
    trackMute, trackSolo, trackArm, trackMonitor, trackToggleRoll,
    trackSelectInstrument, trackEditInstrument, trackVcaGroups, trackPin, trackGuitarTabs, trackMusicScore,
    retiredPracticeCommand, // Reserved so older command mappings cannot trigger a future action.
    menuCommandEnd
};
constexpr bool isNotationLaneCommand(int command)
{
    return command == trackGuitarTabs || command == trackMusicScore;
}
enum class AutomationLaneAction { add, show, hide, remove };
constexpr std::array automationLaneActions {L"Add lane", L"Show lane", L"Hide lane", L"Delete lane"};
constexpr int automationLaneCommand(AutomationLaneAction action, AutomationParameter parameter)
{
    return automationLaneCommandBase + static_cast<int>(action) * static_cast<int>(automationLaneCount) + static_cast<int>(parameter);
}
constexpr bool isAutomationLaneCommand(int command)
{
    return command >= automationLaneCommandBase && command < viewCommandPalette;
}
constexpr auto decodeAutomationLaneCommand(int command)
{
    const auto index = command - automationLaneCommandBase;
    const auto count = static_cast<int>(automationLaneCount);
    return std::pair{static_cast<AutomationLaneAction>(index / count), static_cast<AutomationParameter>(index % count)};
}
constexpr int recentCommandBase = 500;
static_assert(menuCommandEnd < recentCommandBase);
}
