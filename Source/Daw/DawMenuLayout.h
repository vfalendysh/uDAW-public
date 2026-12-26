#pragma once

#include "DawCommands.h"
#include <initializer_list>
#include <juce_core/juce_core.h>

namespace studio
{
using DawMenuEntries = std::initializer_list<std::pair<int, const wchar_t*>>;

template <typename AddMenu, typename AppendCommands, typename AddRecentMenu>
void buildDawMenu(AddMenu add, AppendCommands appendMenuCommands, AddRecentMenu addRecent)
{
    const auto fileMenu = add(L"&File", {{fileNewProject, L"&New..."}, {fileNewTemplate, L"New from template..."},
                                        {fileOpen, L"&Open..."}, {fileStartHub, L"Start hub..."}});
    addRecent(fileMenu);
    appendMenuCommands(fileMenu, {{fileOpenWithoutPlugins, L"Open without plug-ins..."}, {0, nullptr},
                                  {fileSave, L"&Save"}, {fileSaveAs, L"Save &as..."},
                                  {fileSaveTemplate, L"Save as template..."}, {filePortableCopy, L"Save a portable copy..."}, {0, nullptr}});
    add(L"&Import", {{fileImport, L"&Audio..."}, {fileImportMidi, L"&MIDI..."}, {fileImportDawProject, L"&DAWproject..."},
                      {fileImportAaf, L"AAF..."}, {fileImportOtio, L"OpenTimelineIO..."}, {fileImportArdour, L"Ardour session..."},
                      {fileImportTracks, L"Selected tracks from uDAW project..."}}, fileMenu);
    add(L"&Export", {{fileExport, L"&Mix..."}, {fileExportStems, L"&WAV stems..."}, {fileExportMidi, L"M&IDI..."},
                     {fileExportDawProject, L"&DAWproject..."}, {fileExportAaf, L"AAF..."}, {fileExportOtio, L"OpenTimelineIO..."},
                      {fileExportArdour, L"Ardour session..."}, {0, nullptr}, {fileRenderQueue, L"Render queue..."}, {editBounceProcessedRange, L"Render selected paths..."}}, fileMenu);
    appendMenuCommands(fileMenu, {{0, nullptr}, {fileProjectSettings, L"Project se&ttings..."},
                                  {fileInitialSetup, L"Set up workspace and audio devices..."}, {fileInitializeEnvironment, L"Choose workspace folder..."},
                                  {0, nullptr}, {fileQuit, L"E&xit"}});
    const auto editMenu = add(L"&Edit", {{editUndo, L"&Undo"}, {editRedo, L"&Redo"}, {0, nullptr},
                    {editCutSelection, L"Cu&t"}, {editCopySelection, L"&Copy"}, {editPasteSelection, L"&Paste"},
                    {editDuplicateSelection, L"Dup&licate"}, {editDeleteSelection, L"&Delete"},
                    {editSelectAll, L"Select &all"}, {editSelectTrackClips, L"Select all clips on track"}, {0, nullptr},
                    {editSplit, L"Spl&it at playhead"}, {editMuteClip, L"Mute / unmute clips"}, {0, nullptr}});
    add(L"Tools", {{editTrimSelect, L"Select tool"}, {editRangeTool, L"Range tool"}, {editTrimSlip, L"Slip tool"},
                   {editTrimRoll, L"Roll trim tool"}, {editTrimStretch, L"Stretch edge tool"},
                   {editTrimCrossfade, L"Move crossfade tool"}, {editTrimGain, L"Clip gain envelope tool"}}, editMenu);
    appendMenuCommands(editMenu, {{0, nullptr}});
    const auto audioEdits = add(L"Audio edits", {
        {editClipOverrides, L"Clip overrides..."}, {editRenameRegion, L"Rename clip..."},
        {editCopyClipProperties, L"Copy clip properties"}, {editPasteClipProperties, L"Paste clip properties"},
        {0, nullptr}}, editMenu);
    add(L"Timing and tempo", {{editClipTiming, L"Clip timing..."}, {editRepeatAudio, L"Repeat clip..."}, {editAudioLoop, L"Audio loop..."},
        {editDisableAudioLoop, L"Remove audio loop"}, {editBakeAudioLoop, L"Bake audio loop"},
        {editLoopTempo, L"Follow tempo..."}, {editLoopFree, L"Use original loop speed"}, {0, nullptr},
        {editStretchAudio, L"Time stretch..."}, {editWarpMarkers, L"Warp markers..."},
        {editQuantizeAudio, L"Quantize audio..."}, {editPerformanceTempo, L"Tempo from performance..."},
        {editAlignTakes, L"Align audio takes..."}, {editQuantizeLinked, L"Quantize linked tracks..."},
        {editZeroCrossingSnap, L"Snap to zero crossings"},
        {editMatchGroove, L"Match groove..."}}, audioEdits);
    add(L"Sync point", {{editSetClipSync, L"Set sync point at playhead"}, {editClearClipSync, L"Clear sync point"},
                        {editSpotClipSync, L"Move sync point to playhead"}}, audioEdits);
    add(L"Attach to", {{editAttachClip, L"Previous clip on this track"}, {editAttachTrack, L"End of track above"},
                       {editAttachStart, L"Attach to start"}}, audioEdits);
    add(L"Pitch", {{editTransposeAudio, L"Transpose audio..."}, {editPitchCorrection, L"Pitch correction..."},
        {editPitchDetail, L"Pitch detail..."}, {editNotePitch, L"Edit note pitch..."}}, audioEdits);
    add(L"Cleanup and repair", {{editRemoveSilence, L"Remove silence..."}, {editSliceTransients, L"Slice at transients..."},
        {editRepairWaveform, L"Repair waveform in range"}, {editRepairSpectrum, L"Spectral repair..."},
        {editRestoreSpectralSource, L"Restore original clip audio"}, {editRecordingCleanup, L"Recording cleanup..."},
        {editSeparateStems, L"Separate stems..."}}, audioEdits);
    appendMenuCommands(audioEdits, {{0, nullptr}, {editWaveformEditor, L"Open waveform editor..."},
        {editSelectionEffects, L"Apply effects to selection..."}, {editNormalizeClipPeak, L"Normalize clip peaks..."},
        {editClipProcessHistory, L"Clip processing history..."},
        {editPreviewReverse, L"Preview reversed audio"}, {editReverseRegion, L"Reverse audio"}, {editReverseReverb, L"Reverse reverb..."},
        {editReplaceAudio, L"Replace audio..."}, {editBatchSample, L"Layer or replace sample..."}, {0, nullptr},
        {editHealSplit, L"Heal split"}, {editJoinClips, L"Join clips"}, {editConsolidate, L"Consolidate clips"},
        {editPackCompound, L"Pack compound clip"}, {editUnpackCompound, L"Unpack compound clip"}, {0, nullptr}});
    add(L"Convert", {{editAudioToMidi, L"Audio to MIDI..."}, {editTrackToMidi, L"Track to MIDI..."},
                     {trackGuitarTabs, L"&Guitar tabs"}, {trackMusicScore, L"&Music score"},
                     {editSendToSampler, L"Send to sampler"}, {trackDetectChords, L"Detect chords from audio..."}}, audioEdits);
    add(L"Clip edit lock", {{editClipUnlock, L"Unlocked"}, {editClipLockPosition, L"Lock position"},
                            {editClipLockAll, L"Lock editing"}}, editMenu);
    appendMenuCommands(editMenu, {{editMidiEventList, L"MIDI event list..."}});
    add(L"Timeline edits", {{rulerCopyTime, L"Copy time"}, {rulerCutTime, L"Cut time"}, {rulerInsertGap, L"Insert gap"}, {rulerRemoveTime, L"Remove time"},
                          {rulerDuplicateTime, L"Duplicate time"}, {rulerPasteTime, L"Paste time at playhead"}, {0, nullptr},
                          {rulerSaveReusableSection, L"Save reusable section..."}, {rulerPasteReusableSection, L"Insert reusable section..."}}, editMenu);
    add(L"Edit range", {{editCutRange, L"Cut range"}, {editMoveTrackRange, L"Move range to playhead"},
                        {editTrimRange, L"Trim clips to range"}, {editSilenceRange, L"Silence range"},
                        {0, nullptr}, {editBounceDryRange, L"Bounce dry range to new track"}, {0, nullptr},
                        {editClearTrackRange, L"Clear edit range"}}, editMenu);
    add(L"Mar&kers and range", {{rulerMarker, L"Add marker at playhead..."}, {rulerNamedRange, L"Name range as song section..."},
                                {rulerJump, L"Jump to marker or section..."}, {0, nullptr},
                                {rulerClearRange, L"Clear ruler range"}}, editMenu);
    add(L"Nudge clips", {{editNudgeLeft, L"Nudge left"}, {editNudgeRight, L"Nudge right"}, {0, nullptr},
                         {editNudgeSample, L"1 sample"}, {editNudge1Ms, L"1 ms"}, {editNudge10Ms, L"10 ms"},
                         {editNudge100Ms, L"100 ms"}}, editMenu);
    add(L"Fades and crossfades", {{editAutoCrossfade, L"Automatic crossfade"}, {editCrossfade, L"Crossfade overlap"},
                                  {editBatchFades, L"Batch fades..."}, {editCompTransition, L"Comp transition..."}}, editMenu);
    add(L"Clip grouping", {{editGroupClips, L"Group clips"}, {editUngroupClips, L"Ungroup clips"},
                           {editSuspendGroups, L"Suspend clip groups"}, {editAutomationFollowsClips, L"Automation follows clips"}}, editMenu);
    add(L"Ripple &editing", {{editRippleOff, L"Off"}, {editRippleTrack, L"Edited track"}, {editRippleAll, L"All tracks"}}, editMenu);
    appendMenuCommands(editMenu, {{0, nullptr}, {appMidiControl, L"&MIDI control..."}, {appSettings, L"&Settings..."}, {appPluginManager, L"Manage plug-ins..."}});

    const auto trackMenu = add(L"&Track", {});
    add(L"&Add track", {{trackAdd, L"Audio track"}, {trackAddMidi, L"Instrument track"}, {trackAddDrums, L"Drums"},
                       {trackAddSynth, L"Synth track"}, {trackAddModular, L"Modular synth track"},
                       {trackAddGroup, L"Group bus"}}, trackMenu);
    appendMenuCommands(trackMenu, {{0, nullptr}, {trackSettings, L"Track &settings..."}, {trackVcaGroups, L"VCA groups..."}, {trackPin, L"Pin tracks"}, {trackLinkedEditing, L"Linked editing..."},
                                  {trackRename, L"&Rename track"}, {trackColourCommand, L"Track &color..."}, {0, nullptr},
                                  {trackCopy, L"Copy track"}, {trackCut, L"Cut tracks"},
                                  {trackPasteBefore, L"Paste tracks before selection"}, {trackPasteAfter, L"Paste tracks after selection"},
                                  {trackDuplicate, L"&Duplicate track"}, {trackDuplicateSettings, L"Duplicate settings only"}, {0, nullptr}});
    add(L"Track controls", {{trackMute, L"Mute"}, {trackSolo, L"Solo"}, {trackArm, L"Record arm"},
                             {trackMonitor, L"Input monitoring"}}, trackMenu);
    add(L"Instrument", {{trackSelectInstrument, L"Select instrument"}, {trackEditInstrument, L"Edit instrument"}}, trackMenu);
    add(L"Edit lock", {{trackUnlock, L"Unlocked"}, {trackLockPosition, L"Lock position"}, {trackLockAll, L"Lock editing"}}, trackMenu);
    add(L"Select", {{focusPreviousTrack, L"Select previous track"}, {focusNextTrack, L"Select next track"},
                   {0, nullptr}, {trackSelectAll, L"Select all visible tracks"},
                    {trackSelectInstruments, L"Select all visible instrument tracks"}}, trackMenu);
    appendMenuCommands(trackMenu, {{trackMoveUp, L"Move track &up"}, {trackMoveDown, L"Move track dow&n"},
                                  {trackMoveBlock, L"Move tracks..."}, {trackCreateFolder, L"New track folder..."},
                                  {trackHide, L"Hide selected tracks"}, {0, nullptr}});
    add(L"Patches", {{trackPatches, L"Track patches..."}, {trackSavePatch, L"Save patch..."}, {0, nullptr},
                     {trackCopyPatch, L"Copy track patch"}, {trackPastePatch, L"Paste track patch"}}, trackMenu);
    add(L"Sound tools", {{trackPatchMacros, L"Patch macros..."}, {trackSampler, L"Sampler..."}, {trackDrumPads, L"Drum pads..."},
                          {trackGuitarRig, L"Legacy guitar rig..."}}, trackMenu);
    add(L"MIDI tools", {{trackToggleRoll, L"Open piano roll"}, {trackOpenDrumEditor, L"Open drum editor"}, {trackGenerateDrummer, L"Auto drummer..."}, {trackGenerateBass, L"Auto bass..."},
                         {trackGeneratePiano, L"Auto piano..."}, {trackMidiRandomizer, L"MIDI randomizer..."}, {trackCleanMidi, L"Clean up MIDI..."}, {trackInstrumentAutomation, L"Automate instrument parameters..."}}, trackMenu);
    const auto automation = add(L"Automation", {{trackHostMacros, L"Host macros..."}, {trackHostModulation, L"Host modulation..."},
                                                {0, nullptr}}, trackMenu);
    for (size_t action = 0; action < automationLaneActions.size(); ++action)
    {
        const auto lanes = add(automationLaneActions[action], {}, automation);
        for (size_t position = 0; position < automationStageOrder.size(); ++position)
        {
            if (position > 0) appendMenuCommands(lanes, {{0, nullptr}});
            const auto stage = juce::String(automationStageNames[static_cast<size_t>(automationStageOrder[position])]);
            for (size_t field = 0; field < automationParameterNames.size(); ++field)
            {
                const auto parameter = automationParameter(automationStageOrder[position], static_cast<AutomationParameter>(field));
                const auto label = stage + " " + juce::String(automationParameterNames[field]).toLowerCase();
                appendMenuCommands(lanes, {{automationLaneCommand(static_cast<AutomationLaneAction>(action),
                    parameter), label.toWideCharPointer()}});
            }
        }
    }
    appendMenuCommands(automation, {{0, nullptr}, {trackAutoShow, L"Show lanes on this track"},
                                    {trackAutoHide, L"Hide lanes on this track"}});
    add(L"Track si&ze", {{trackSuperCompact, L"S&uper compact"}, {trackCompact, L"&Compact"},
                        {trackNormal, L"&Standard"}, {trackExpand, L"&Expanded"}}, trackMenu);
    appendMenuCommands(trackMenu, {{0, nullptr}});
    const auto takes = add(L"Takes and comps", {{trackTakeLanes, L"Show take lanes"}, {trackTakePicker, L"Manage takes..."},
                                                {trackAlternativesCommand, L"Track alternatives..."},
                                                {trackLinkedComps, L"Linked comp versions..."}, {0, nullptr},
                                                {trackAuditionTake, L"Audition take"}, {editAuditionCompSource, L"Audition the source take"},
                                                {trackCompTake, L"Use whole take"}, {trackCompRange, L"Use take in ruler range"}}, trackMenu);
    add(L"Copy comp to new track", {{trackCopyComp, L"Whole comp"}, {trackCopyCompRange, L"Comp in ruler range"}}, takes);
    appendMenuCommands(takes, {{trackFlattenComp, L"Flatten comp..."}});
    appendMenuCommands(trackMenu, {{0, nullptr}});
    add(L"Bounce to audio", {{trackBounce, L"Mute source track"}, {trackBounceKeep, L"Keep source audible"}}, trackMenu);
    add(L"Split stereo to mono", {{trackSplitStereoKeep, L"Keep original muted"}, {trackSplitStereoReplace, L"Replace original"}}, trackMenu);
    appendMenuCommands(trackMenu, {{trackFreeze, L"Freeze / unfreeze track"}, {trackMerge, L"Merge tracks..."},
                                  {trackAppendAudio, L"A&ppend audio..."}, {trackFollowTranspose, L"Follow section transposition"},
                                  {trackRhythmLoops, L"Rhythm loops..."}});
    add(L"Auto score", {{trackAutoScore, L"Add auto score"}, {trackShowAutoScore, L"Show auto score"},
                        {0, nullptr}, {trackRemoveAutoScore, L"Remove auto score"}}, trackMenu);
    add(L"Export track", {{trackExportWav, L"WAV..."}, {trackExportMidi, L"MIDI..."}}, trackMenu);
    appendMenuCommands(trackMenu, {{0, nullptr}, {trackRemove, L"De&lete track"}});

    const auto transportMenu = add(L"T&ransport", {{transportPlay, L"&Play / pause"}, {transportStop, L"&Stop"},
                         {transportBack, L"&Back one bar"}, {transportForward, L"&Forward one bar"}, {0, nullptr},
                         {transportRecordReady, L"Record ready..."}, {transportRecord, L"&Record / end take"}, {transportRetryTake, L"Retry take"},
                         {transportCaptureAudio, L"Capture recent audio"},
                         {transportCaptureMidi, L"Capture recent MIDI"},
                         {transportLowLatency, L"Low-latency monitoring"}, {transportLowLatencySettings, L"Low-latency settings..."},
                         {transportLooper, L"L&ive looper / keep layers"},
                         {transportWriteFaders, L"Record fa&der moves"}, {transportWriteDeviceTouch, L"Touch write device automation"}, {0, nullptr},
                         {transportLoop, L"&Loop ruler range"}, {transportPunch, L"P&unch in"}});
    const auto toolsMenu = add(L"T&ools", {{viewAssistant, L"AI commands"}, {viewRefineMix, L"Refine mix with AI"},
                         {0, nullptr}, {viewReferenceComparison, L"Reference track comparison..."},
                         {viewGuitarHarmony, L"Guitar harmony"}, {viewSongSections, L"Song sections..."}});
    add(L"Performance tools", {{viewAutoLooper, L"Auto looper..."}, {viewSceneLauncher, L"Song section launcher..."}, {viewClipLauncher, L"Per-track clip launcher..."},
                               {viewTuner, L"Tuner"}}, toolsMenu);
    const auto viewMenu = add(L"&View", {{viewCommandPalette, L"Command &palette..."}, {0, nullptr},
                         {viewZoomIn, L"Zoom &in"}, {viewZoomOut, L"Zoom &out"},
                     {viewFollow, L"&Follow playhead"}});
    add(L"Workspace", {{viewRecordWorkspace, L"Record"}, {viewEditWorkspace, L"Edit"},
                        {viewMixWorkspace, L"Mix"}, {viewInstrumentWorkspace, L"Instruments"},
                        {0, nullptr}, {viewEditingViews, L"Saved editing views..."}}, viewMenu);
    add(L"All automation lanes", {{viewShowAutomation, L"Show all automation lanes"}, {viewHideAutomation, L"Hide all automation lanes"},
                                  {viewCompactAutomation, L"Compact all automation lanes"}, {viewExpandAutomation, L"Expand all automation lanes"}}, viewMenu);
    add(L"All track si&zes", {{viewSuperCompactTracks, L"S&uper compact"}, {viewCompactTracks, L"&Compact"}, {viewOptimalTrackHeights, L"&Standard"},
                             {viewExpandTracks, L"&Expanded"}}, viewMenu);
    appendMenuCommands(viewMenu, {{viewShowAllTracks, L"Show all tracks"},
                                  {viewArrangementNavigator, L"Track navigator and song minimap"}, {viewSmallTrackIcons, L"Small track icons"}});
    add(L"Timeline", {{viewAnalyzerOverview, L"Song overview"}, {viewChordTrack, L"Chord track"},
                      {viewOverrideTrack, L"Override track"}, {0, nullptr},
                      {viewBarTimes, L"Show time beside bar numbers"}, {viewGridOverTracks, L"Show grid lines over tracks"}}, viewMenu);
    add(L"Track views", {{trackAnalysisCommand, L"Track analysis"}, {viewEffectsRack, L"Effects rack"},
                             {viewDeviceDock, L"Device dock"}}, viewMenu);
    appendMenuCommands(viewMenu, {{0, nullptr}, {viewMixer, L"&Mixer"}, {viewMixingConsole, L"Mixing console"}, {viewLevelMeters, L"Level meters"}, {viewTimeBar, L"Show time bar under controls"},
                                  {viewPluginLibrary, L"Plug-in and preset library..."}, {viewVirtualKeyboard, L"Virtual keyboard"}});
    add(L"Routing and monitoring", {{viewSignalPath, L"Signal path"}, {viewRoutingMatrix, L"Routing matrix..."},
                                   {viewCueMixes, L"Monitor and cue mixes..."}, {viewOutputControl, L"Output control..."}, {viewHardwareInsert, L"Hardware insert..."}}, viewMenu);
    appendMenuCommands(viewMenu, {{0, nullptr}, {viewProjectHistory, L"Project history"},
                                  {0, nullptr}, {viewFullScreen, L"Full scree&n"}});
    add(L"&Help", {{helpUserGuide, L"&User guide..."}, {appShortcuts, L"&Keyboard shortcuts..."},
                   {helpReleaseNotes, L"&Release notes..."}, {0, nullptr},
#if JUCE_WINDOWS
                   {helpSoftwareUpdates, L"&Software updates..."}, {0, nullptr},
#endif
                   {helpAbout, L"&About uDAW..."}});
}
}
