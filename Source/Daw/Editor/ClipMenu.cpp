#include "Editor.h"
#include "../ContextMenu.h"

namespace studio::app
{
void Editor::showClipMenu(juce::Point<int> pointer)
{
    if (timeline.hasMixedSelection())
    {
        showMixedClipMenu(pointer);
        return;
    }
    const auto index = timeline.selected;
    const auto project = session.arrangement();
    if (!juce::isPositiveAndBelow(index, static_cast<int>(project.clips.size())))
        return;
    const auto muted = project.clips[static_cast<size_t>(index)].muted;
    ContextMenu groups{appPreferences.keyBindings};
    auto& menu = groups.tools();
    const auto group = timeline.selection().size() > 1;
    groups.primary().addItem(editClipOverrides, "Clip overrides...", enabledCommand(editClipOverrides));
    groups.primary().addItem(editRenameRegion, selectedTake() ? "Rename take..." : "Rename clip...", enabledCommand(editRenameRegion));
    groups.primary().addItem(editMuteClip, muted ? "Unmute" : "Mute", enabledCommand(editMuteClip));
    menu.addSeparator();
    groups.clipboard().addItem(editCutClips, group ? "Cut clips" : "Cut clip", enabledCommand(editCutClips));
    groups.clipboard().addItem(editCopyClip, group ? "Copy clips" : "Copy clip", enabledCommand(editCopyClip));
    groups.clipboard().addItem(editPaste, pasteLabel(), enabledCommand(editPaste));
    groups.clipboard().addItem(editDuplicate, group ? "Duplicate clips" : "Duplicate clip", enabledCommand(editDuplicate));
    menu.addItem(editSelectTrackClips, "Select all clips on track", enabledCommand(editSelectTrackClips));
    DawMenu properties{appPreferences.keyBindings};
    properties.addItem(editCopyClipProperties, "Copy clip properties", enabledCommand(editCopyClipProperties));
    properties.addItem(editPasteClipProperties, "Paste clip properties", enabledCommand(editPasteClipProperties));
    menu.addSubMenu("Clip properties", properties);
    menu.addItem(editGroupClips, "Group clips", enabledCommand(editGroupClips));
    menu.addItem(editUngroupClips, "Ungroup clips", enabledCommand(editUngroupClips));
    addEditLockMenu(menu, editClipUnlock, project.clips[static_cast<size_t>(index)].editLock);
    menu.addSeparator();
    menu.addItem(editSplit, "Split at playhead", enabledCommand(editSplit));
    if (group) menu.addItem(editJoinClips, "Join clips", enabledCommand(editJoinClips));
    menu.addItem(editClipTiming, "Clip timing...", enabledCommand(editClipTiming));
    menu.addItem(editQuantizeAudio, "Quantize audio...", enabledCommand(editQuantizeAudio));
    menu.addItem(editHealSplit, "Heal split", enabledCommand(editHealSplit));
    DawMenu trimming{appPreferences.keyBindings};
    trimming.addItem(editTrimSelect, "Select tool", enabledCommand(editTrimSelect), checkedCommand(editTrimSelect));
    trimming.addItem(editTrimSlip, "Slip tool", enabledCommand(editTrimSlip), checkedCommand(editTrimSlip));
    trimming.addItem(editTrimRoll, "Roll trim tool", enabledCommand(editTrimRoll), checkedCommand(editTrimRoll));
    trimming.addItem(editTrimStretch, "Stretch edge tool", enabledCommand(editTrimStretch), checkedCommand(editTrimStretch));
    trimming.addSeparator();
    trimming.addItem(editZeroCrossingSnap, "Snap to zero crossings", enabledCommand(editZeroCrossingSnap),
                     checkedCommand(editZeroCrossingSnap));
    menu.addSubMenu("Audio trim tools", trimming);
    DawMenu fades{appPreferences.keyBindings};
    fades.addItem(editAutoCrossfade, "Automatic crossfade", enabledCommand(editAutoCrossfade), checkedCommand(editAutoCrossfade));
    fades.addItem(editTrimCrossfade, "Move crossfade tool", enabledCommand(editTrimCrossfade), checkedCommand(editTrimCrossfade));
    fades.addItem(editTrimGain, "Clip gain envelope tool", enabledCommand(editTrimGain), checkedCommand(editTrimGain));
    fades.addItem(editBatchFades, "Batch fades...", enabledCommand(editBatchFades));
    fades.addSeparator();
    fades.addItem(editCrossfade, "Crossfade overlap", enabledCommand(editCrossfade));
    if (enabledCommand(editCompTransition)) fades.addItem(editCompTransition, "Comp transition...");
    menu.addSubMenu("Fades and crossfades", fades);
    DawMenu sync{appPreferences.keyBindings};
    sync.addItem(editSetClipSync, "Set sync point at playhead", enabledCommand(editSetClipSync));
    sync.addItem(editSpotClipSync, "Move sync point to playhead", enabledCommand(editSpotClipSync));
    sync.addItem(editClearClipSync, "Clear sync point", enabledCommand(editClearClipSync));
    menu.addSubMenu("Sync point", sync);
    DawMenu loopEdits{appPreferences.keyBindings};
    loopEdits.addItem(editRepeatAudio, "Repeat clip...", enabledCommand(editRepeatAudio));
    loopEdits.addItem(editAudioLoop, "Audio loop...", enabledCommand(editAudioLoop));
    if (project.clips[static_cast<size_t>(index)].loop)
    {
        const auto& loop = *project.clips[static_cast<size_t>(index)].loop;
        loopEdits.addSeparator();
        loopEdits.addItem(editLoopTempo, "Follow tempo...", enabledCommand(editLoopTempo), loop.followsTempo());
        if (loop.followsTempo()) loopEdits.addItem(editLoopFree, "Use original loop speed", enabledCommand(editLoopFree));
        loopEdits.addItem(editDisableAudioLoop, "Remove audio loop", enabledCommand(editDisableAudioLoop));
        loopEdits.addItem(editBakeAudioLoop, "Bake audio loop", enabledCommand(editBakeAudioLoop));
    }
    menu.addSubMenu("Loop and repeat", loopEdits);
    DawMenu timing{appPreferences.keyBindings};
    timing.addItem(editStretchAudio, "Time stretch...", enabledCommand(editStretchAudio));
    timing.addItem(editWarpMarkers, "Warp markers...", enabledCommand(editWarpMarkers));
    timing.addItem(editPerformanceTempo, "Tempo from performance...", enabledCommand(editPerformanceTempo));
    timing.addItem(editAlignTakes, "Align audio takes...", enabledCommand(editAlignTakes));
    if (enabledCommand(editQuantizeLinked))
        timing.addItem(editQuantizeLinked, "Quantize linked tracks...");
    timing.addItem(editMatchGroove, "Match groove...", enabledCommand(editMatchGroove));
    menu.addSubMenu("Timing and groove", timing);
    DawMenu audio{appPreferences.keyBindings};
    audio.addItem(editWaveformEditor, "Open waveform editor...", enabledCommand(editWaveformEditor));
    audio.addSeparator();
    audio.addItem(editRemoveSilence, "Remove silence...", enabledCommand(editRemoveSilence));
    audio.addItem(editSliceTransients, "Slice at transients...", enabledCommand(editSliceTransients));
    audio.addItem(editRepairWaveform, "Repair waveform in range", enabledCommand(editRepairWaveform));
    audio.addItem(editRepairSpectrum, "Spectral repair...", enabledCommand(editRepairSpectrum));
    audio.addItem(editRecordingCleanup, "Recording cleanup...", enabledCommand(editRecordingCleanup));
    audio.addItem(editClipProcessHistory, "Clip processing history...", enabledCommand(editClipProcessHistory));
    if (enabledCommand(editRestoreSpectralSource)) audio.addItem(editRestoreSpectralSource, "Restore original clip audio");
    audio.addItem(editNormalizeClipPeak, "Normalize clip peaks...", enabledCommand(editNormalizeClipPeak));
    const auto& selectedClip = project.clips[static_cast<size_t>(index)];
    audio.addItem(editSelectionEffects, selectedClip.hasEditableOfflineChain() ? "Edit offline FX..." : "Apply effects to selection...",
                  enabledCommand(editSelectionEffects));
    audio.addSeparator();
    audio.addItem(editTransposeAudio, "Transpose audio...", enabledCommand(editTransposeAudio));
    audio.addItem(editPitchCorrection, "Pitch correction...", enabledCommand(editPitchCorrection));
    audio.addItem(editPitchDetail, "Pitch detail...", enabledCommand(editPitchDetail));
    audio.addItem(editNotePitch, "Edit note pitch...", enabledCommand(editNotePitch));
    audio.addItem(editAudioToMidi, "Audio to MIDI...", enabledCommand(editAudioToMidi));
    if (timeline.selectedTrack == selectedClip.track)
    {
        audio.addItem(trackGuitarTabs, "Guitar tabs", enabledCommand(trackGuitarTabs), checkedCommand(trackGuitarTabs));
        audio.addItem(trackMusicScore, "Music score", enabledCommand(trackMusicScore), checkedCommand(trackMusicScore));
    }
    audio.addItem(editSendToSampler, "Send to sampler", enabledCommand(editSendToSampler));
    audio.addItem(editSeparateStems, "Separate stems...", enabledCommand(editSeparateStems));
    audio.addItem(editReverseRegion, "Reverse audio", enabledCommand(editReverseRegion));
    audio.addItem(editReverseReverb, "Reverse reverb...", enabledCommand(editReverseReverb));
    audio.addItem(editPreviewReverse, session.isPreviewingAudio() ? "Stop preview" : "Preview reversed audio", enabledCommand(editPreviewReverse));
    audio.addItem(editConsolidate, "Consolidate clips", enabledCommand(editConsolidate));
    audio.addItem(editPackCompound, "Pack compound clip", enabledCommand(editPackCompound));
    audio.addItem(editUnpackCompound, "Unpack compound clip", enabledCommand(editUnpackCompound));
    audio.addSeparator();
    audio.addItem(editReplaceAudio, "Replace audio...", enabledCommand(editReplaceAudio));
    audio.addItem(editBatchSample, "Layer or replace sample...", enabledCommand(editBatchSample));
    menu.addSubMenu("Audio edits", audio);
    const auto& menuClip = project.clips[static_cast<size_t>(index)];
    const auto canAuditionSource = menuClip.lane == 0 && menuClip.compSource.has_value();
    if (canAuditionSource || hasManagedTakes(project, project.clips[static_cast<size_t>(index)].track))
    {
        DawMenu takes{appPreferences.keyBindings};
        takes.addItem(trackTakePicker, "Manage takes...", enabledCommand(trackTakePicker));
        if (canAuditionSource) takes.addItem(editAuditionCompSource, "Audition the source take");
        if (selectedTake())
        {
            takes.addItem(trackAuditionTake, auditionClip == index ? "Stop audition" : "Audition take", enabledCommand(trackAuditionTake));
            takes.addItem(trackCompTake, "Use whole take", enabledCommand(trackCompTake));
            takes.addItem(trackCompRange, "Use take in ruler range", enabledCommand(trackCompRange));
        }
        takes.addSeparator();
        takes.addItem(trackCopyComp, "Copy comp to new track", enabledCommand(trackCopyComp));
        takes.addItem(trackCopyCompRange, "Copy comp in ruler range to new track", enabledCommand(trackCopyCompRange));
        takes.addItem(trackFlattenComp, "Flatten comp...", enabledCommand(trackFlattenComp));
        menu.addSubMenu("Take", takes);
    }
    const auto attachSame = attachmentPoint(project, index, editAttachClip).has_value();
    const auto attachAbove = attachmentPoint(project, index, editAttachTrack).has_value();
    DawMenu attach{appPreferences.keyBindings};
    attach.addItem(editAttachStart, "Attach to start", enabledCommand(editAttachStart));
    if (attachSame) attach.addItem(editAttachClip, "Previous clip on this track", enabledCommand(editAttachClip));
    if (attachAbove) attach.addItem(editAttachTrack, "End of track above", enabledCommand(editAttachTrack));
    if (!attachSame && !attachAbove)
        menu.addItem(editAttachStart, "Attach to start", enabledCommand(editAttachStart));
    else menu.addSubMenu("Attach to", attach, enabledCommand(editAttachStart) || enabledCommand(editAttachClip) || enabledCommand(editAttachTrack));
    menu.addSeparator();
    groups.destructive().addItem(editDelete, group ? "Delete clips" : "Delete clip", enabledCommand(editDelete));
    groups.build().showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), index, track = selectedClip.track,
                                      selection = timeline.selection(), revision = project.revision, pointer](int command) {
        auto* editor = safe.getComponent();
        if (command != 0 && editor != nullptr && editor->timeline.selected == index &&
            editor->session.revision() == revision && editor->timeline.selection() == selection &&
            (!isNotationLaneCommand(command) || editor->timeline.selectedTrack == track) &&
            !editor->timeline.hasMixedSelection() && editor->enabledCommand(command))
        {
            if (command == editClipOverrides) editor->showClipOverrides(pointer);
            else editor->runCommand(command);
        }
    });
}
}
