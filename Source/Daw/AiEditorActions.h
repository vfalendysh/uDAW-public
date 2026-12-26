#pragma once

#include "DawCommands.h"
#include "Session.h"

namespace ai
{
struct MenuAction
{
    const char* key;
    int command;
    const char* label;
    bool trackRequired = false;
    bool changesProject = false;
};

// Requests use the same handlers and availability checks as the DAW menus.
inline constexpr std::array menuActions {
    MenuAction{"undo", studio::editUndo, "Undo"},
    MenuAction{"redo", studio::editRedo, "Redo"},
    MenuAction{"saveProject", studio::fileSave, "Save project"},
    MenuAction{"projectSettings", studio::fileProjectSettings, "Open project settings"},
    MenuAction{"projectBrowser", studio::fileProjectBrowser, "Open the project browser"},
    MenuAction{"renderQueue", studio::fileRenderQueue, "Open the render queue"},
    MenuAction{"exportMix", studio::fileExport, "Open mix export settings"},
    MenuAction{"exportStems", studio::fileExportStems, "Open stem export settings"},
    MenuAction{"settings", studio::appSettings, "Open Settings"},
    MenuAction{"shortcuts", studio::appShortcuts, "Open Keyboard Shortcuts"},
    MenuAction{"managePlugins", studio::appPluginManager, "Open Manage Plug-ins"},
    MenuAction{"midiControl", studio::appMidiControl, "Open MIDI control settings"},
    MenuAction{"commandPalette", studio::viewCommandPalette, "Open the command palette"},
    MenuAction{"mixer", studio::viewMixer, "Toggle Mixer"},
    MenuAction{"outputControl", studio::viewOutputControl, "Open Output Control"},
    MenuAction{"routingMatrix", studio::viewRoutingMatrix, "Open the routing matrix"},
    MenuAction{"cueMixes", studio::viewCueMixes, "Open cue mixes"},
    MenuAction{"levelMeters", studio::viewLevelMeters, "Open level meters"},
    MenuAction{"effectsRack", studio::viewEffectsRack, "Show or hide the integrated effects rack for the selected channel"},
    MenuAction{"tuner", studio::viewTuner, "Open Tuner"},
    MenuAction{"songSections", studio::viewSongSections, "Open song sections"},
    MenuAction{"projectHistory", studio::viewProjectHistory, "Toggle project history"},
    MenuAction{"arrangementNavigator", studio::viewArrangementNavigator, "Toggle track navigator and song minimap"},
    MenuAction{"analyzerOverview", studio::viewAnalyzerOverview, "Toggle the song overview"},
    MenuAction{"trackAnalysis", studio::trackAnalysisCommand, "Show or hide the signal analysis lane below the selected track or Master"},
    MenuAction{"editingViews", studio::viewEditingViews, "Open saved editing views"},
    MenuAction{"guitarHarmony", studio::viewGuitarHarmony, "Open Guitar Harmony"},
    MenuAction{"sceneLauncher", studio::viewSceneLauncher, "Open the scene launcher"},
    MenuAction{"autoLooper", studio::viewAutoLooper, "Open Auto Looper"},
    MenuAction{"lowLatencySettings", studio::transportLowLatencySettings, "Open low-latency settings"},
    MenuAction{"recordReady", studio::transportRecordReady, "Open Record Ready"},
    MenuAction{"zoomIn", studio::viewZoomIn, "Zoom in"},
    MenuAction{"zoomOut", studio::viewZoomOut, "Zoom out"},
    MenuAction{"fullScreen", studio::viewFullScreen, "Toggle full screen"},
    MenuAction{"showAllTracks", studio::viewShowAllTracks, "Show all hidden tracks"},
    MenuAction{"compactAllTracks", studio::viewCompactTracks, "Make all tracks compact"},
    MenuAction{"expandAllTracks", studio::viewExpandTracks, "Expand all tracks"},
    MenuAction{"standardAllTracks", studio::viewOptimalTrackHeights, "Set all tracks to standard height"},
    MenuAction{"superCompactAllTracks", studio::viewSuperCompactTracks, "Make all tracks super compact"},
    MenuAction{"recordWorkspace", studio::viewRecordWorkspace, "Switch to the Record workspace"},
    MenuAction{"editWorkspace", studio::viewEditWorkspace, "Switch to the Edit workspace"},
    MenuAction{"mixWorkspace", studio::viewMixWorkspace, "Switch to the Mix workspace"},
    MenuAction{"instrumentWorkspace", studio::viewInstrumentWorkspace, "Switch to the Instruments workspace"},
    MenuAction{"backOneBar", studio::transportBack, "Move back one bar"},
    MenuAction{"forwardOneBar", studio::transportForward, "Move forward one bar"},
    MenuAction{"clearRange", studio::rulerClearRange, "Clear the ruler range"},
    MenuAction{"captureAudio", studio::transportCaptureAudio, "Capture recent audio", false, true},
    MenuAction{"captureMidi", studio::transportCaptureMidi, "Capture recent MIDI", false, true},
    MenuAction{"trackSettings", studio::trackSettings, "Open track settings", true},
    MenuAction{"trackPatches", studio::trackPatches, "Open track patches", true},
    MenuAction{"signalPath", studio::viewSignalPath, "Open the signal path", true},
    MenuAction{"openDrumEditor", studio::trackOpenDrumEditor, "Open the drum editor", true},
    MenuAction{"trackExport", studio::trackExportWav, "Open track WAV export settings", true},
    MenuAction{"hideTrack", studio::trackHide, "Hide track", true},
    MenuAction{"compactTrack", studio::trackCompact, "Make track compact", true},
    MenuAction{"expandTrack", studio::trackExpand, "Expand track", true},
    MenuAction{"standardTrack", studio::trackNormal, "Set track to standard height", true},
    MenuAction{"superCompactTrack", studio::trackSuperCompact, "Make track super compact", true},
    MenuAction{"selectTrackClips", studio::editSelectTrackClips, "Select all clips on track", true},
    MenuAction{"copyTrackPatch", studio::trackCopyPatch, "Copy track patch", true},
    MenuAction{"pasteTrackPatch", studio::trackPastePatch, "Paste track patch", true, true},
    MenuAction{"linkedEditing", studio::trackLinkedEditing, "Open linked editing settings", true},
    MenuAction{"trackAlternatives", studio::trackAlternativesCommand, "Open track alternatives", true},
    MenuAction{"manageTakes", studio::trackTakePicker, "Manage takes", true},
    MenuAction{"splitStereoKeep", studio::trackSplitStereoKeep, "Split stereo track to mono and keep the original", true, true},
    MenuAction{"splitStereoReplace", studio::trackSplitStereoReplace, "Split stereo track to mono and replace the original", true, true},
    MenuAction{"rippleOff", studio::editRippleOff, "Turn ripple editing off"},
    MenuAction{"rippleTrack", studio::editRippleTrack, "Enable ripple editing on the edited track"},
    MenuAction{"rippleAll", studio::editRippleAll, "Enable ripple editing on all tracks"},
    MenuAction{"rangeTool", studio::editRangeTool, "Toggle the range tool"},
    MenuAction{"selectTool", studio::editTrimSelect, "Choose the select tool"},
    MenuAction{"slipTool", studio::editTrimSlip, "Choose the slip tool"},
    MenuAction{"rollTool", studio::editTrimRoll, "Choose the roll trim tool"},
    MenuAction{"stretchTool", studio::editTrimStretch, "Choose the stretch edge tool"},
    MenuAction{"newProject", studio::fileNewProject, "Ask for a new project name and create a project with defaults"},
    MenuAction{"newFromTemplate", studio::fileNewTemplate, "Choose a project template"},
    MenuAction{"openProject", studio::fileOpen, "Open the project file picker"},
    MenuAction{"openWithoutPlugins", studio::fileOpenWithoutPlugins, "Open the project picker with plug-ins disabled"},
    MenuAction{"saveAs", studio::fileSaveAs, "Open Save Project As"},
    MenuAction{"saveTemplate", studio::fileSaveTemplate, "Save a project template"},
    MenuAction{"savePortableCopy", studio::filePortableCopy, "Save a portable project copy"},
    MenuAction{"importAudio", studio::fileImport, "Open the audio import picker"},
    MenuAction{"importMidi", studio::fileImportMidi, "Open the MIDI import picker"},
    MenuAction{"importDawProject", studio::fileImportDawProject, "Open the DAWproject import picker"},
    MenuAction{"importAaf", studio::fileImportAaf, "Open the AAF import picker"},
    MenuAction{"importOtio", studio::fileImportOtio, "Open the OpenTimelineIO import picker"},
    MenuAction{"importArdour", studio::fileImportArdour, "Open the Ardour import picker"},
    MenuAction{"exportMidi", studio::fileExportMidi, "Open MIDI export"},
    MenuAction{"exportDawProject", studio::fileExportDawProject, "Open DAWproject export"},
    MenuAction{"exportAaf", studio::fileExportAaf, "Open AAF export"},
    MenuAction{"exportOtio", studio::fileExportOtio, "Open OpenTimelineIO export"},
    MenuAction{"exportArdour", studio::fileExportArdour, "Open Ardour export"},
    MenuAction{"recoverAutosave", studio::fileRecover, "Open autosave recovery"},
    MenuAction{"selectAllTracks", studio::trackSelectAll, "Select all visible tracks"},
    MenuAction{"selectInstrumentTracks", studio::trackSelectInstruments, "Select all visible instrument tracks"},
    MenuAction{"previousTrack", studio::focusPreviousTrack, "Select the previous track"},
    MenuAction{"nextTrack", studio::focusNextTrack, "Select the next track"},
    MenuAction{"rhythmLoops", studio::trackRhythmLoops, "Open rhythm loops"},
    MenuAction{"trackColorPicker", studio::trackColourCommand, "Open the track color picker", true},
    MenuAction{"saveTrackPatch", studio::trackSavePatch, "Save a track patch", true},
    MenuAction{"patchMacros", studio::trackPatchMacros, "Open track patch macros", true},
    MenuAction{"sampler", studio::trackSampler, "Open the sampler", true},
    MenuAction{"guitarRig", studio::trackGuitarRig, "Open the legacy guitar rig", true},
    MenuAction{"autoDrummer", studio::trackGenerateDrummer, "Open Auto Drummer", true},
    MenuAction{"autoBass", studio::trackGenerateBass, "Open Auto Bass", true},
    MenuAction{"autoPiano", studio::trackGeneratePiano, "Open Auto Piano", true},
    MenuAction{"instrumentAutomation", studio::trackInstrumentAutomation, "Open instrument automation controls", true},
    MenuAction{"showAutomation", studio::trackAutoShow, "Show existing automation lanes", true},
    MenuAction{"hideAutomation", studio::trackAutoHide, "Hide automation lanes", true},
    MenuAction{"takeLanes", studio::trackTakeLanes, "Toggle take lanes", true},
    MenuAction{"linkedComps", studio::trackLinkedComps, "Open linked comp versions", true},
    MenuAction{"appendAudio", studio::trackAppendAudio, "Open the append-audio picker", true},
    MenuAction{"trackExportMidi", studio::trackExportMidi, "Open MIDI track export", true},
    MenuAction{"freezeTrack", studio::trackFreeze, "Toggle track freeze", true},
    MenuAction{"bounceMute", studio::trackBounce, "Bounce the track and mute its source", true},
    MenuAction{"bounceKeep", studio::trackBounceKeep, "Bounce the track and keep its source audible", true},
    MenuAction{"copyComp", studio::trackCopyComp, "Copy the whole comp to a new track", true, true},
    MenuAction{"copyCompRange", studio::trackCopyCompRange, "Copy the comp in the ruler range to a new track", true, true},
    MenuAction{"flattenComp", studio::trackFlattenComp, "Open Flatten Comp for the track", true},
    MenuAction{"autoScore", studio::trackAutoScore, "Generate an auto score for the track", true},
    MenuAction{"showAutoScore", studio::trackShowAutoScore, "Toggle auto score on the track", true, true},
    MenuAction{"removeAutoScore", studio::trackRemoveAutoScore, "Remove auto score from the track", true, true},
    MenuAction{"retryTake", studio::transportRetryTake, "Retry the last take"},
    MenuAction{"recordFaders", studio::transportWriteFaders, "Toggle fader recording"},
    MenuAction{"saveSection", studio::rulerSaveReusableSection, "Save the ruler range as a reusable section"},
    MenuAction{"pasteSection", studio::rulerPasteReusableSection, "Open the reusable section picker"},
    MenuAction{"chordTrack", studio::viewChordTrack, "Toggle the chord track"},
    MenuAction{"overrideTrack", studio::viewOverrideTrack, "Toggle the override track"},
    MenuAction{"clipGainTool", studio::editTrimGain, "Choose the clip gain envelope tool"}
};

enum class EditorActionType
{
    menu, copyTrack, cutTrack, pasteTrack, duplicateTrack, splitAudio, splitMidi, renameTrack, routeTrack,
    placeTrack, lockTrack, createTrack, selectTrack, showTrack, addMarker, renameMarker, removeMarker, seek,
    metronome, countIn, snap, follow, loop, punch, lowLatency, instrument, editInstrument, selectInstrument,
    meter, rulerRange, timeEdit, trackRange, section, setSend, removeSend, newProject
};

struct EditorAction
{
    EditorActionType type;
    int track = -1, command = 0;
    juce::String text;
    double time = 0.0;
    std::optional<juce::Uuid> anchor;
    bool settingsOnly = false;
    std::optional<PluginSlot> instrument;
    TimeRange range;
};
}
