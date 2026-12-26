#pragma once

#include "DawShortcuts.h"
#include "KeyboardMenu.h"
#include "../Shared/Ui/ControlStyle.h"
#include "../Shared/Ui/UiLanguage.h"

namespace studio
{
class DawLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    static constexpr int calloutSurfaceColourId = 0x2a40100;

    juce::AlertWindow* createAlertWindow(const juce::String&, const juce::String&, const juce::String&,
        const juce::String&, const juce::String&, juce::MessageBoxIconType, int, juce::Component*) override;
    int getAlertWindowButtonHeight() override;
    void drawAlertBox(juce::Graphics&, juce::AlertWindow&, const juce::Rectangle<int>&, juce::TextLayout&) override;

    void drawCallOutBoxBackground(juce::CallOutBox& box, juce::Graphics& graphics,
                                 const juce::Path& outline, juce::Image& shadow) override
    {
        LookAndFeel_V4::drawCallOutBoxBackground(box, graphics, outline, shadow);
        if (box.isColourSpecified(calloutSurfaceColourId))
        {
            graphics.setColour(box.findColour(calloutSurfaceColourId));
            graphics.fillPath(outline);
            graphics.setColour(grid);
            graphics.strokePath(outline, juce::PathStrokeType(1.0f));
        }
    }

    void drawPopupMenuItem(juce::Graphics& graphics, const juce::Rectangle<int>& bounds,
                           bool separator, bool active, bool highlighted, bool ticked, bool submenu,
                           const juce::String& title, const juce::String& shortcut, const juce::Drawable* icon,
                           const juce::Colour* colour) override
    {
        // V4 adds a gap after the icon only if it has a drawable to paint.
        LookAndFeel_V4::drawPopupMenuItem(graphics, bounds, separator, active, highlighted, ticked, submenu,
                                         title, shortcut, icon || separator ? icon : &emptyIcon, colour);
        if (!separator && !icon && ticked)
        {
            // Paint the standard check in the gutter, since V4 gives a drawable priority over it.
            const auto* tickColour = colour;
            const auto selected = findColour(juce::PopupMenu::highlightedTextColourId);
            if (active && highlighted) tickColour = &selected;
            LookAndFeel_V4::drawPopupMenuItem(graphics, bounds, false, active, false, true, false, {}, {}, nullptr, tickColour);
        }
    }

private:
    const juce::DrawablePath emptyIcon;
};

inline const char* dawMenuGlyph(int id)
{
    switch (id)
    {
        case fileNewProject: case fileNewTemplate: case fileStartHub:
            return "M4 2.5H9.5L12.5 5.5V14H4ZM9.5 2.5V5.5H12.5M6 9.5H10.5M8.25 7.5V11.5";
        case fileOpen: case fileOpenWithoutPlugins: case fileProjectBrowser: case fileInitializeEnvironment:
            return "M2 6V4H6L7.5 5.5H13V7M2 6V13H12L14.5 7H5L2 13";
        case fileSave: case fileSaveAs: case fileSaveTemplate: case filePortableCopy:
            return "M2.5 13.5V2.5H11L13.5 5V13.5ZM5 2.5V6H10V2.5M5 13.5V9H11V13.5";
        case fileImport: case fileImportTracks: case fileImportMidi: case fileImportDawProject: case fileImportAaf: case fileImportOtio:
        case fileImportArdour:
            return "M8 2V10M4.5 6.5L8 10L11.5 6.5M3 10.5V14H13V10.5";
        case fileExport: case fileExportStems: case fileExportMidi: case fileExportDawProject: case fileExportAaf:
        case fileExportOtio: case fileExportArdour:
            return "M8 10V2M4.5 5.5L8 2L11.5 5.5M3 10.5V14H13V10.5";
        case editUndo: case fileRecover:
            return "M5.5 2.5L2.5 5.5L5.5 8.5M2.5 5.5H9.5C14.5 5.5 14.5 12.5 9.5 12.5H7.5";
        case editRedo:
            return "M10.5 2.5L13.5 5.5L10.5 8.5M13.5 5.5H6.5C1.5 5.5 1.5 12.5 6.5 12.5H8.5";
        case editCopyClip: case editDuplicate: case trackCopy: case trackDuplicate: case editCopySelection:
        case editDuplicateSelection:
            return "M3 11H1.75V2.25H10.5V3.5M5 5H14V14H5Z";
        case editPaste: case trackPasteBefore: case trackPasteAfter: case editPasteSelection:
            return "M5 4H3V14H13V4H11M5 2.5H11V5.5H5ZM6 8H10M6 11H10";
        case editDelete: case trackRemove: case editDeleteSelection:
            return "M2.5 4H13.5M5.5 4V2H10.5V4M4 4L4.75 14H11.25L12 4M6.5 6.5V11.5M9.5 6.5V11.5";
        case trackAdd: case trackAddMidi: case trackAddDrums: case trackAddGroup:
            return "M2 8H14M8 2V14";
        case appPluginManager:
            return "M3 6H13L12 10Q11 12 8 12Q5 12 4 10ZM6 6V2.5M10 6V2.5M8 12V14";
        case appSettings: case fileInitialSetup: case fileProjectSettings: case trackSettings: case viewMixer: case viewMixingConsole:
            return "M3 2V14M8 2V14M13 2V14M1.5 6H4.5M6.5 10H9.5M11.5 5H14.5";
        case transportPlay:
            return "M4 2.5L13 8L4 13.5Z";
        case transportStop:
            return "M3.5 3.5H12.5V12.5H3.5Z";
        case transportRecord: case transportRecordReady:
            return "M8 2.5C15.25 2.5 15.25 13.5 8 13.5C0.75 13.5 0.75 2.5 8 2.5Z";
        case viewAnalyzerOverview: case trackAnalysisCommand: case viewEffectsRack: case viewDeviceDock: case viewPluginLibrary:
        case viewReferenceComparison: case viewRefineMix:
            return "M1 2H15V14H1ZM1 10H15M3 7L5 5L7 8L10 4L13 7";
        case viewLevelMeters:
            return "M2 13V8H4V13ZM7 13V5H9V13ZM12 13V2H14V13Z";
        case viewTuner:
            return "M2 11C4 4 12 4 14 11M8 12L11 6";
        case viewCommandPalette:
            return "M12 7A5 5 0 1 1 2 7A5 5 0 1 1 12 7M10.5 10.5L14 14";
        case viewZoomIn:
            return "M12 7A5 5 0 1 1 2 7A5 5 0 1 1 12 7M10.5 10.5L14 14M4.5 7H9.5M7 4.5V9.5";
        case viewZoomOut:
            return "M12 7A5 5 0 1 1 2 7A5 5 0 1 1 12 7M10.5 10.5L14 14M4.5 7H9.5";
        case helpUserGuide: case helpReleaseNotes:
            return "M4 2.5H9.5L12.5 5.5V14H4ZM9.5 2.5V5.5H12.5M6 8.5H10.5M6 11H10.5";
        case helpAbout:
            return "M8 1.5C16.5 1.5 16.5 14.5 8 14.5C-.5 14.5 -.5 1.5 8 1.5ZM8 4.5V5M8 7V11";
        case editCutSelection: case editCutClips: case editCutRange: case trackCut: case editSplit:
        case editSliceTransients: case editTrimRange: case rulerCutTime:
            return "M5 5L14 14M5 11L14 2M2 3C5 1 7 5 4 6C1 7 0 4 2 3M2 13C5 15 7 11 4 10C1 9 0 12 2 13";
        case editWaveformEditor: case editAudioToMidi: case editTrackToMidi: case editClipOverrides: case editClipTiming:
        case editRecordingCleanup: case editRepairWaveform: case editRepairSpectrum: case editRestoreSpectralSource:
        case editClipProcessHistory: case editConsolidate: case editReplaceAudio: case editBatchSample: case editReverseReverb: case trackAppendAudio:
        case trackAutoScore: case trackDetectChords: case editNormalizeClipPeak:
            return "M1.5 8H4L6 3L9 13L11 6L12.5 8H14.5";
        case editRenameRegion: case trackRename: case editNotePitch: case editPitchDetail: case editPitchCorrection:
        case editTransposeAudio: case trackLinkedEditing: case trackColourCommand: case editRemoveSilence:
        case editCopyClipProperties: case editPasteClipProperties: case editSelectTrackClips: case editSelectAll: case editBounceDryRange:
        case editBounceProcessedRange:
            return "M3 12L3.75 9L11.5 1.75L14.25 4.5L7 12L3 13ZM10 3L13 6";
        case editStretchAudio: case editWarpMarkers: case editQuantizeAudio: case editQuantizeLinked:
        case editMatchGroove: case editPerformanceTempo: case editTrimStretch: case editTrimSlip: case editTrimRoll:
        case editNudgeLeft: case editNudgeRight: case editNudgeSample: case editNudge1Ms: case editNudge10Ms:
        case editNudge100Ms: case editMoveTrackRange:
            return "M2 8H14M2 8L5 5M2 8L5 11M14 8L11 5M14 8L11 11";
        case transportLoop: case transportLooper: case viewAutoLooper: case editAudioLoop: case editDisableAudioLoop:
        case editBakeAudioLoop: case editLoopTempo: case editLoopFree: case editRepeatAudio:
            return "M12.5 5H5C1.5 5 1.5 11 5 11H11C14.5 11 14.5 6 12.5 6M10 2.5L12.5 5L10 7.5";
        case trackMoveUp: case focusPreviousTrack:
            return "M8 13.5V2.5M3.5 7L8 2.5L12.5 7";
        case trackMoveDown: case focusNextTrack:
            return "M8 2.5V13.5M3.5 9L8 13.5L12.5 9";
        case trackMoveBlock: case editRippleOff: case editRippleTrack: case editRippleAll: case trackBounce:
        case trackBounceKeep: case trackExportWav: case trackExportMidi: case trackSplitStereoKeep:
        case trackSplitStereoReplace: case trackDuplicateSettings: case trackCreateFolder: case trackSelectAll:
        case trackSelectInstruments:
            return "M2 3.5H8M2 8H8M2 12.5H8M11.5 12.5V3.5M9.5 5.5L11.5 3.5L13.5 5.5";
        case editClipUnlock: case editClipLockPosition: case editClipLockAll: case trackUnlock: case trackLockPosition:
        case trackLockAll: case trackFreeze:
            return "M2.75 7H13.25V14H2.75ZM5 7V4.5C5 .5 11 .5 11 4.5V7M8 10V11.5";
        case trackMerge: case editGroupClips: case editUngroupClips: case editSuspendGroups: case editJoinClips:
        case editPackCompound: case editUnpackCompound: case trackCopyComp: case trackCopyCompRange:
        case trackFlattenComp: case trackLinkedComps:
            return "M2.5 3H13.5V7H2.5ZM2.5 9H13.5V13H2.5ZM5 3V13";
        case trackTakeLanes: case trackAuditionTake: case trackCompTake: case trackCompRange: case trackTakePicker:
        case trackAlternativesCommand: case editAlignTakes: case editCompTransition: case editAuditionCompSource:
            return "M2 3H9V8H2ZM5 5H12V10H5M8 7H14V12H8";
        case viewOutputControl:
            return "M2 13V8H4V13ZM7 13V5H9V13ZM12 13V2H14V13Z";
        case trackAutoShow: case trackAutoHide: case trackInstrumentAutomation: case transportWriteFaders: case transportWriteDeviceTouch: case editAutomationFollowsClips:
        case editTrimGain:
            return "M2 11L6 6L10 9L14 3M2 11V14H14M5 6H7M9 9H11";
        case editRangeTool: case editTrimSelect: case editSilenceRange: case editClearTrackRange: case rulerClearRange:
        case rulerCopyTime: case rulerRemoveTime: case rulerPasteTime: case rulerDuplicateTime: case rulerInsertGap:
            return "M5 3H2V13H5M11 3H14V13H11M6.5 8H9.5";
        case editCrossfade: case editAutoCrossfade: case editTrimCrossfade: case editBatchFades: case editHealSplit:
            return "M2 13H14M2 12C6 12 7 4 14 4M2 4C9 4 10 12 14 12";
        case rulerMarker: case rulerNamedRange: case rulerJump: case rulerSaveReusableSection:
        case rulerPasteReusableSection: case editSetClipSync: case editClearClipSync: case editSpotClipSync:
        case viewSongSections:
            return "M3 14V2H13L10 5.5L13 9H3";
        case transportLowLatency: case transportLowLatencySettings: case viewCueMixes: case trackGuitarRig:
        case editMuteClip:
            return "M2 6H5L8 3V13L5 10H2ZM10.5 5.5C13 7 13 9 10.5 10.5M12.5 3.5C16 5 16 11 12.5 12.5";
        case helpShortcuts: case appShortcuts: case appMidiControl: case trackAddSynth: case trackAddModular: case trackGeneratePiano: case trackMidiRandomizer: case trackCleanMidi:
        case editMidiEventList:
            return "M1.5 4H14.5V12H1.5ZM4 6.5H4.5M7.75 6.5H8.25M11.5 6.5H12M5 9H11";
        case trackFollowTranspose: case trackGenerateBass: case viewChordTrack: case viewGuitarHarmony:
        case trackShowAutoScore: case trackRemoveAutoScore: case trackGuitarTabs: case trackMusicScore:
            return "M6 12V3L13 1.5V10M6 12C6 9 2 9 2 12C2 14 6 14 6 12M13 10C13 7 9 7 9 10C9 12 13 12 13 10";
        case trackOpenDrumEditor: case trackGenerateDrummer: case trackRhythmLoops:
            return "M2 5H14L12.5 12H3.5ZM3 7H13M7 4L3 1.5M10 4L13 1.5";
        case transportBack: case editReverseRegion: case editPreviewReverse:
            return "M3 3V13M13 3L5 8L13 13Z";
        case transportForward:
            return "M13 3V13M3 3L11 8L3 13Z";
        case transportPunch: case transportRetryTake: case transportCaptureAudio: case transportCaptureMidi:
            return "M8 2.5C15.25 2.5 15.25 13.5 8 13.5C0.75 13.5 0.75 2.5 8 2.5Z";
        case editSelectionEffects: case trackSampler: case trackDrumPads: case trackPatchMacros: case trackPatches: case trackSavePatch:
        case trackCopyPatch: case trackPastePatch:
            return "M5 2V5M11 2V5M4 5H12V8C12 13 4 13 4 8ZM8 11.5V14";
        case viewProjectHistory:
            return "M3 5A5.5 5.5 0 1 1 3 11M3 2V5H6M8 5V8L10 9.5";
        case viewShowAllTracks: case viewFollow: case trackHide:
            return "M1.5 8C5 3 11 3 14.5 8C11 13 5 13 1.5 8ZM8 8.3V7.7";
        case viewFullScreen: case viewEditingViews: case viewRecordWorkspace: case viewEditWorkspace:
        case viewMixWorkspace: case viewInstrumentWorkspace:
            return "M2 6V2H6M10 2H14V6M14 10V14H10M6 14H2V10";
        case viewRoutingMatrix: case viewSceneLauncher: case viewArrangementNavigator: case viewOverrideTrack:
        case trackCompact: case trackNormal: case trackExpand: case trackSuperCompact: case viewCompactTracks:
        case viewExpandTracks: case viewSuperCompactTracks: case viewOptimalTrackHeights:
            return "M2 2H14V14H2ZM2 6H14M2 10H14M6 2V14M10 2V14";
        case viewSignalPath: case editAttachClip: case editAttachTrack: case editAttachStart:
            return "M2 3H5V6H2ZM11 10H14V13H11ZM5 4.5H9V11.5H11";
        case fileRenderQueue:
            return "M3 3H13M3 8H13M3 13H13M1.5 3H1.7M1.5 8H1.7M1.5 13H1.7";
        case fileQuit:
            return "M8 2H3V14H8M6 8H14M11 5L14 8L11 11";
        case viewAssistant:
            return "M3 4H13C14 4 14 5 14 6V11H8L4 14V11H2V6C2 5 2 4 3 4ZM5 7H5.5M8 7H8.5M11 7H11.5";
        default: return isAutomationLaneCommand(id) ? "M2 11L6 6L10 9L14 3M2 11V14H14M5 6H7M9 9H11" : nullptr;
    }
}

inline const char* dawMenuGroupGlyph(const juce::String& caption)
{
    const auto title = caption.removeCharacters("&");
    if (title == "Audio edits") return "M1.5 8H4L6 3L9 13L11 6L12.5 8H14.5";
    if (title == "Pitch and repair") return "M1.5 8H4L6 3L9 13L11 6L12.5 8H14.5";
    if (title == "MIDI tools") return "M1.5 4H14.5V12H1.5ZM4 6.5H4.5M7.75 6.5H8.25M11.5 6.5H12M5 9H11";
    if (title == "Fades and crossfades") return "M2 13H14M2 12C6 12 7 4 14 4M2 4C9 4 10 12 14 12";
    if (title == "Nudge clips") return "M2 8H14M2 8L5 5M2 8L5 11M14 8L11 5M14 8L11 11";
    if (title == "Audio trim tools") return "M3 12L3.75 9L11.5 1.75L14.25 4.5L7 12L3 13ZM10 3L13 6";
    if (title == "Audio timing") return "M2 8H14M2 8L5 5M2 8L5 11M14 8L11 5M14 8L11 11";
    if (title == "Timeline edits") return "M5 3H2V13H5M11 3H14V13H11M6.5 8H9.5";
    if (title == "Edit range") return "M5 3H2V13H5M11 3H14V13H11M6.5 8H9.5";
    if (title == "Clip grouping") return "M2.5 3H13.5V7H2.5ZM2.5 9H13.5V13H2.5ZM5 3V13";
    if (title == "Automation") return "M2 11L6 6L10 9L14 3M2 11V14H14M5 6H7M9 9H11";
    if (title == "Patches") return "M5 2V5M11 2V5M4 5H12V8C12 13 4 13 4 8ZM8 11.5V14";
    if (title == "Sound tools") return "M5 2V5M11 2V5M4 5H12V8C12 13 4 13 4 8ZM8 11.5V14";
    if (title == "Takes and comps") return "M2 3H9V8H2ZM5 5H12V10H5M8 7H14V12H8";
    if (title == "Convert") return "M1.5 8H4L6 3L9 13L11 6L12.5 8H14.5";
    if (title == "Select") return "M2 3.5H8M2 8H8M2 12.5H8M11.5 12.5V3.5M9.5 5.5L11.5 3.5L13.5 5.5";
    if (title == "Take management") return "M2 3H9V8H2ZM5 5H12V10H5M8 7H14V12H8";
    if (title == "Copy comp to new track") return "M2 3H9V8H2ZM5 5H12V10H5M8 7H14V12H8";
    if (title == "Track size") return "M2 2H14V14H2ZM2 6H14M2 10H14M6 2V14M10 2V14";
    if (title == "All track sizes") return "M2 2H14V14H2ZM2 6H14M2 10H14M6 2V14M10 2V14";
    if (title == "Edit tracks") return "M2 3.5H8M2 8H8M2 12.5H8M11.5 12.5V3.5M9.5 5.5L11.5 3.5L13.5 5.5";
    if (title == "Markers and range") return "M3 14V2H13L10 5.5L13 9H3";
    if (title == "Workspace") return "M2 6V2H6M10 2H14V6M14 10V14H10M6 14H2V10";
    if (title == "Performance tools") return "M12.5 5H5C1.5 5 1.5 11 5 11H11C14.5 11 14.5 6 12.5 6M10 2.5L12.5 5L10 7.5";
    if (title == "Routing and monitoring") return "M2 3H5V6H2ZM11 10H14V13H11ZM5 4.5H9V11.5H11";
    if (title == "Recording") return "M8 2.5C15.25 2.5 15.25 13.5 8 13.5C0.75 13.5 0.75 2.5 8 2.5Z";
    if (title == "Bounce to audio") return "M1.5 8H4L6 3L9 13L11 6L12.5 8H14.5";
    if (title == "Split stereo to mono") return "M1.5 8H4L6 3L9 13L11 6L12.5 8H14.5";
    if (title == "Export track") return "M13 3V13M3 3L11 8L3 13Z";
    if (title == "Loop and tempo") return "M12.5 5H5C1.5 5 1.5 11 5 11H11C14.5 11 14.5 6 12.5 6M10 2.5L12.5 5L10 7.5";
    if (title == "Clip properties") return "M3 12L3.75 9L11.5 1.75L14.25 4.5L7 12L3 13ZM10 3L13 6";
    if (title == "Audio repair") return "M1.5 8H4L6 3L9 13L11 6L12.5 8H14.5";
    if (title == "Audio processing") return "M5 2V5M11 2V5M4 5H12V8C12 13 4 13 4 8ZM8 11.5V14";
    if (title == "Tools") return "M3 12L3.75 9L11.5 1.75L14.25 4.5L7 12L3 13ZM10 3L13 6";
    if (title == "Editing tools") return "M3 12L3.75 9L11.5 1.75L14.25 4.5L7 12L3 13ZM10 3L13 6";
    if (title == "Timing and tempo") return dawMenuGlyph(editStretchAudio);
    if (title == "Pitch") return dawMenuGlyph(editTransposeAudio);
    if (title == "Cleanup and repair") return dawMenuGlyph(editRepairWaveform);
    if (title == "Import") return dawMenuGlyph(fileImport);
    if (title == "Export") return dawMenuGlyph(fileExport);
    if (title == "Open recent") return dawMenuGlyph(fileOpen);
    if (title == "Add track") return dawMenuGlyph(trackAdd);
    return nullptr;
}

inline std::unique_ptr<juce::Drawable> menuDrawable(const char* glyph)
{
    if (!glyph) return {};
    auto icon = std::make_unique<juce::DrawablePath>();
    icon->setPath(juce::Drawable::parseSVGPath(glyph));
    icon->setFill(juce::FillType(juce::Colours::transparentBlack));
    icon->setStrokeFill(juce::FillType(secondary));
    icon->setStrokeType(juce::PathStrokeType(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    return icon;
}

class DawMenu final : public UiMenu
{
public:
    DawMenu() = default;
    explicit DawMenu(const shortcuts::Profile& bindings) : keys(&bindings) {}
    using UiMenu::addSubMenu;
    using UiMenu::showMenuAsync;

    void showMenuAsync(const Options& options, std::function<void(int)> callback)
    {
        UiMenu::showMenuAsync(KeyboardMenuAnchor::apply(options), std::move(callback));
    }


    void addItem(int id, const char* label, bool enabled = true, bool checked = false)
    {
        addItem(id, menuCaption(label), enabled, checked);
    }

    void addItem(int id, const juce::String& caption, bool enabled = true, bool checked = false)
    {
        juce::PopupMenu::Item item(caption);
        item.itemID = id;
        item.isEnabled = enabled;
        item.isTicked = checked;
        // The check replaces the notation icon in the shared JUCE menu gutter.
        if (!isNotationLaneCommand(id) || !checked)
            item.image = menuDrawable(dawMenuGlyph(id));
        if (keys) item.shortcutKeyDescription = shortcuts::menuHint(*keys, id);
        juce::PopupMenu::addItem(std::move(item));
    }

    void addSubMenu(const char* label, juce::PopupMenu submenu, bool enabled = true,
                    std::unique_ptr<juce::Drawable> image = {}, bool checked = false, int id = 0)
    {
        if (!image) image = menuDrawable(dawMenuGroupGlyph(label));
        UiMenu::addSubMenu(label, std::move(submenu), enabled, std::move(image), checked, id);
    }

private:
    const shortcuts::Profile* keys = nullptr;
};
}
