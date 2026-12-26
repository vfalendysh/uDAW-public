#include "Editor.h"
#include "../ContextMenu.h"
#include "../../Shared/UserWorkspace.h"
#include "../EditLockChecks.h"
#include "../MidiEventListView.h"
#include "../NoteTransformView.h"

namespace studio::app
{
void Editor::showMidiMenu(int track, const std::optional<juce::Uuid>& id, double time)
{
    if (id && timeline.hasMixedSelection())
    {
        showMixedClipMenu(juce::Desktop::getMousePosition());
        return;
    }
    const auto active = findMidiClip(id);
    const auto project = session.arrangement();
    const auto drums = juce::isPositiveAndBelow(track, static_cast<int>(project.tracks.size())) &&
                       project.tracks[static_cast<size_t>(track)].drumKit;
    ContextMenu groups{appPreferences.keyBindings};
    auto& menu = groups.tools();
    const auto addNotationLanes = [&] {
        if (!active || track < 0 || trackIndex(active->track) != track || timeline.selectedTrack != track) return;
        if (!drums || checkedCommand(trackGuitarTabs))
            groups.primary().addItem(trackGuitarTabs, "Guitar tabs", enabledCommand(trackGuitarTabs), checkedCommand(trackGuitarTabs));
        if (!drums || checkedCommand(trackMusicScore))
            groups.primary().addItem(trackMusicScore, "Music score", enabledCommand(trackMusicScore), checkedCommand(trackMusicScore));
    };
    if (active && timeline.midiSelection().size() > 1)
    {
        addNotationLanes();
        groups.clipboard().addItem(editCutClips, "Cut MIDI patterns", enabledCommand(editCutClips));
        groups.clipboard().addItem(editCopyClip, "Copy MIDI patterns", enabledCommand(editCopyClip));
        groups.clipboard().addItem(editPaste, pasteLabel(), enabledCommand(editPaste));
        groups.clipboard().addItem(editDuplicate, "Duplicate patterns", enabledCommand(editDuplicate));
        menu.addItem(editSelectTrackClips, "Select all clips on track", enabledCommand(editSelectTrackClips));
        menu.addSeparator();
        menu.addItem(editGroupClips, "Group clips", enabledCommand(editGroupClips));
        menu.addItem(editUngroupClips, "Ungroup clips", enabledCommand(editUngroupClips));
        addEditLockMenu(menu, editClipUnlock, active->editLock);
        menu.addItem(editSplit, "Split at playhead", enabledCommand(editSplit));
        groups.primary().addItem(editMuteClip, "Mute / unmute clips", enabledCommand(editMuteClip));
        groups.destructive().addItem(editDelete, "Delete patterns", enabledCommand(editDelete));
        groups.build().showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), revision = project.revision,
                                      track, selected = timeline.midiSelection()](int command) {
            if (auto* editor = safe.getComponent(); editor && command != 0 && editor->session.revision() == revision &&
                !editor->timeline.hasMixedSelection() && editor->timeline.midiSelection() == selected &&
                (!isNotationLaneCommand(command) || editor->timeline.selectedTrack == track) && editor->enabledCommand(command))
                editor->runCommand(command);
        });
        return;
    }
    const auto editable = !session.hasRecording();
    groups.primary().addItem(1, active ? (drums ? "Open drum editor" : "Open piano roll")
                          : (drums ? "New drum pattern" : "New MIDI pattern"), editable);
    if (active)
    {
        addNotationLanes();
        menu.addItem(editMidiEventList, "MIDI event list...", enabledCommand(editMidiEventList));
        groups.primary().addItem(10, active->takeLane > 0 ? "Rename take..." : "Rename pattern...",
                     editable && !studio::lockedClip(project, *active, false));
        groups.primary().addItem(editMuteClip, active->muted ? "Unmute pattern" : "Mute pattern", enabledCommand(editMuteClip));
        menu.addSeparator();
        if (active->takeLane > 0 || active->compSource || enabledCommand(trackTakePicker))
        {
            DawMenu takes{appPreferences.keyBindings};
            takes.addItem(trackTakePicker, "Manage takes...", enabledCommand(trackTakePicker));
            if (active->takeLane == 0 && active->compSource) takes.addItem(editAuditionCompSource, "Audition the source take");
            if (active->takeLane > 0)
            {
                takes.addItem(16, auditionMidiClip == active->id ? "Stop audition" : "Audition take", editable);
                takes.addItem(17, "Use whole take", editable);
                takes.addItem(18, "Use take in ruler range", editable && bar.range.valid());
            }
            takes.addSeparator();
            takes.addItem(trackCopyComp, "Copy comp to new track", enabledCommand(trackCopyComp));
            takes.addItem(trackCopyCompRange, "Copy comp in ruler range to new track", enabledCommand(trackCopyCompRange));
            takes.addItem(trackFlattenComp, "Flatten comp...", enabledCommand(trackFlattenComp));
            menu.addSubMenu("Take", takes);
        }
        groups.clipboard().addItem(editCutClips, "Cut MIDI pattern", enabledCommand(editCutClips));
        groups.clipboard().addItem(editCopyClip, "Copy MIDI pattern", enabledCommand(editCopyClip));
        groups.clipboard().addItem(editPaste, pasteLabel(), enabledCommand(editPaste));
        groups.clipboard().addItem(editDuplicate, "Duplicate pattern", enabledCommand(editDuplicate));
        if (!active->drummer && !active->band)
            groups.clipboard().addItem(19, "Duplicate linked pattern", editable && enabledCommand(editMidiEventList));
        if (!active->patternLink.isNull())
            menu.addItem(20, "Make pattern independent", editable && enabledCommand(editMidiEventList));
        if (!active->clipGroup.isNull())
            menu.addItem(editUngroupClips, "Ungroup clips", enabledCommand(editUngroupClips));
        addEditLockMenu(menu, editClipUnlock, active->editLock);
        menu.addItem(editSelectTrackClips, "Select all clips on track", enabledCommand(editSelectTrackClips));
        menu.addSeparator();
        const auto canEditPattern = enabledCommand(editMidiEventList);
        DawMenu patternEdits{appPreferences.keyBindings};
        patternEdits.addItem(editSplit, "Split at playhead", enabledCommand(editSplit));
        patternEdits.addItem(3, "Repeat twice", canEditPattern);
        patternEdits.addItem(4, "Make repeats independent", canEditPattern && active->length > active->pattern->beats);
        patternEdits.addItem(11, "Transpose pattern...", canEditPattern);
        const auto regions = session.arrangement().midiClips;
        patternEdits.addItem(12, "Join with next pattern", canEditPattern && std::any_of(regions.begin(), regions.end(),
            [&](const MidiClip& next) {
                return next.track == active->track && next.takeLane == active->takeLane && next.id != active->id && next.beat >= active->end() - 1e-8;
            }));
        patternEdits.addItem(13, "Match groove...", canEditPattern && !stretchBusy && timeline.trackCount() > 1);
        menu.addSubMenu("Pattern edits", patternEdits);
        if (active->drummer)
            menu.addItem(14, "Edit drummer region...", editable);
        if (active->band)
            menu.addItem(21, "Edit backing region...", editable);
        if (active->steps)
        {
            menu.addItem(15, "Advanced step sequencer...", editable);
            menu.addItem(22, "Convert steps to MIDI notes", editable);
        }
        groups.properties().addItem(6, "Export MIDI pattern...", editable);
        groups.destructive().addItem(editDelete, "Delete pattern", enabledCommand(editDelete));
    }
    else
    {
        groups.clipboard().addItem(editPaste, pasteLabel(), enabledCommand(editPaste));
        menu.addItem(editSelectTrackClips, "Select all clips on track", enabledCommand(editSelectTrackClips));
        menu.addSeparator();
        menu.addItem(8, "Add instrument track", enabledCommand(trackAddMidi));
        menu.addItem(trackCreateFolder, "New track folder...", enabledCommand(trackCreateFolder));
    }
    groups.build().showMenuAsync(juce::PopupMenu::Options{}, [safe = juce::Component::SafePointer<Editor>(this), track, id, time, revision = project.revision](int action) {
        auto* editor = safe.getComponent();
        if (!editor || action == 0 || editor->session.hasRecording() || editor->session.revision() != revision ||
            (isNotationLaneCommand(action) && (!id || editor->timeline.selectedTrack != track)) ||
            (id && (editor->timeline.selectedMidi != id || editor->timeline.midiSelection().size() != 1 ||
                    editor->timeline.hasMixedSelection())) ||
            (action >= fileOpen && action < menuCommandEnd && !editor->enabledCommand(action)))
            return;
        if (action == editAuditionCompSource)
        {
            if (id)
                if (const auto comp = editor->findMidiClip(*id); comp && comp->compSource && comp->takeLane == 0)
                    editor->showTakePicker(comp->compSource, comp->length);
            return;
        }
        if (isNotationLaneCommand(action) || action == trackCreateFolder || action == editUngroupClips || action == editMidiEventList ||
            action == editCopyClip || action == editCutClips || action == editPaste || action == editDelete ||
            action == editSelectTrackClips || action == trackCopyComp ||
            action == trackCopyCompRange || action == trackFlattenComp || action == trackTakePicker ||
            (action >= editClipUnlock && action <= editClipLockAll))
        {
            if (editor->enabledCommand(action)) editor->runCommand(action);
            return;
        }
        if (action == 1)
            editor->openPianoRoll(track, id, time);
        else if (action == 8)
            editor->addTrack(true);
        else if (auto clip = editor->findMidiClip(id))
        {
            if (action == editDuplicate) editor->duplicateMidi(*clip);
            if (action == editSplit) editor->splitMidi(*clip);
            if (action == 3)
            {
                clip->length += clip->pattern->beats;
                if (editor->session.putMidiClip(*clip)) editor->midiEdited();
            }
            if (action == 4 && editor->session.separateMidiRepeats(clip->id)) editor->midiEdited();
            if (action == editMuteClip) editor->timeline.toggleMidiMute(*clip);
            if (action == 6) editor->chooseMidiFile(true, clip->id);
            if (action == 10 || action == 11) editor->editMidiRegion(*clip, action == 11);
            if (action == 13) editor->showAudioQuantize(true, *clip);
            if (action == 14) editor->showDrummerRegion(*clip);
            if (action == 21 && clip->band)
            {
                if (clip->band->player == BandDesign::Player::bass) editor->showMidiGenerator(true, *clip);
                else editor->showAutoPiano(*clip);
            }
            if (action == 15) editor->showDrumSteps(*clip);
            if (action == 22 && clip->steps)
            {
                // The canonical pattern already contains the rendered hits, including partial cycles.
                clip->steps.reset();
                if (editor->session.putMidiClip(*clip)) editor->midiEdited();
                else editor->setStatus("Could not convert the pattern. Check linked clip locks.");
            }
            if (action == 16) editor->auditionMidiTake(*clip);
            if (action == 17 || action == 18) editor->commitMidiTake(clip->id, action == 18 ? editor->bar.range : TimeRange{});
            if (action == 19)
            {
                if (const auto linked = editor->session.duplicateLinkedMidiClip(clip->id))
                {
                    editor->timeline.selectMidi(*linked, track);
                    editor->midiEdited();
                }
                else editor->setStatus("Could not place a linked copy after this pattern.");
            }
            if (action == 20 && editor->session.makeMidiPatternIndependent(clip->id)) editor->midiEdited();
            if (action == 12)
            {
                if (editor->session.joinNextMidiClip(clip->id)) editor->midiEdited();
                else editor->setStatus("Join requires two patterns with the same mute and transpose settings.");
            }
        }
    });
}

void Editor::editMidiRegion(MidiClip clip, bool transpose)
{
    const auto initial = transpose ? juce::String(clip.transpose) : clip.name;
    promptText(transpose ? "Transpose pattern" : clip.takeLane > 0 ? "Rename take" : "Rename pattern",
               transpose ? "Semitones (-24 to +24)" : clip.takeLane > 0 ? "Take name" : "Clip name",
               initial, transpose ? 3 : 120, transpose ? "+-0123456789" : "",
        [safe = juce::Component::SafePointer<Editor>(this), clip, transpose, revision = session.revision()](juce::String value) mutable {
            auto* editor = safe.getComponent();
            if (!editor || editor->session.revision() != revision || value.isEmpty()) return;
            if (transpose)
            {
                const auto shift = parseInteger(value, -24, 24);
                if (!shift) { editor->setStatus("Choose a shift between -24 and +24 semitones."); return; }
                if (clip.transpose == *shift) return;
                clip.transpose = *shift;
            }
            else
            {
                if (clip.name == value) return;
                clip.name = value;
            }
            if (editor->session.putMidiClip(clip)) editor->midiEdited();
        });
}

void Editor::splitMidi(const MidiClip& clip)
{
    const auto right = session.splitMidiClip(clip.id, session.position());
    if (!right)
    {
        setStatus("Place the playhead inside the selected pattern to split.");
        return;
    }
    const auto project = session.arrangement();
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(),
        [&](const Track& row) { return row.id == clip.track; });
    if (track != project.tracks.end())
        timeline.selectMidi(*right, static_cast<int>(track - project.tracks.begin()));
    midiEdited();
}

void Editor::duplicateMidi(MidiClip clip)
{
    const auto source = clip.id;
    clip.beat = clip.end();
    clip.id = juce::Uuid();
    clip.clipGroup = juce::Uuid::null();
    clip.editLock = EditLock::none;
    clip.patternLink = juce::Uuid::null();
    if (session.putMidiClip(clip, source))
    {
        timeline.selectMidi(clip.id, timeline.selectedTrack);
        midiEdited();
    }
    else
        setStatus("The duplicated pattern would exceed the timeline.");
}

namespace
{
std::function<int(int, double)> pitchConstraint(const Arrangement& project, const MidiClip& clip)
{
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const auto& item) {
        return item.id == clip.track;
    });
    if (track == project.tracks.end() || track->drumKit || !locksMidiEditing(track->midiScaleLock)) return {};
    TempoDisplay display;
    display.update(project.timing());
    return [display = std::move(display), start = clip.beat](int key, double beat) {
        return display.map().keyAtQuarter(start + beat).nearestMidiPitch(key);
    };
}
}

void Editor::showNoteTransform(const juce::Uuid& id, const std::set<int>& notes, double grid)
{
    const auto clip = findMidiClip(id);
    const auto project = session.arrangement();
    if (!clip || session.hasRecording() || studio::lockedClip(project, *clip, false)) return;
    const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& item) {
        return item.id == clip->track;
    });
    if (track == project.tracks.end() || track->frozen) return;
    auto form = std::make_unique<NoteTransformView>(*clip->pattern, notes, grid);
    form->constrainPitch = pitchConstraint(project, *clip);
    const juce::Component::SafePointer<Editor> safe(this);
    const juce::Component::SafePointer<NoteTransformView> view(form.get());
    auto preview = std::make_shared<uint64_t>(0);
    form->audition = [safe, view, preview, track = *track](const MidiPattern& pattern) {
        auto* editor = safe.getComponent();
        if (!editor || editor->session.hasRecording()) return;
        auto sound = track;
        if ((sound.instrument && !sound.instrument->live && !sound.instrument->bypassed) ||
            !PluginRuntime::cloneTrackPlugins(sound, editor->session.sampleRate()))
        {
            if (view) view->setStatus("Load the track instrument before previewing.");
            return;
        }
        editor->previewTrackSound(std::move(sound), {}, std::make_shared<const MidiPattern>(pattern), false, true);
        *preview = editor->soundPreviewRequest;
    };
    form->stopAudition = [safe, preview] {
        if (auto* editor = safe.getComponent(); editor && *preview != 0 && *preview == editor->soundPreviewRequest)
            editor->stopSoundPreview();
    };
    form->submit = [safe, view, clip = *clip, revision = project.revision](MidiPattern notes) mutable {
        auto* editor = safe.getComponent();
        if (!editor) return false;
        auto replacement = clip;
        replacement.drummer.reset();
        replacement.steps.reset();
        replacement.band.reset();
        replacement.pattern = std::make_shared<MidiPattern>(std::move(notes));
        if (editor->session.editMidiClips({std::move(replacement)}, {}, revision))
        {
            editor->midiEdited();
            return true;
        }
        if (view) view->setStatus("The pattern changed before the edit could be applied.");
        return false;
    };
    launchRecordingEdit("Transform notes", std::move(form));
}

void Editor::showMidiEventList(const juce::Uuid& id)
{
    const auto project = session.arrangement();
    const auto current = findMidiClip(id);
    if (!current || session.hasRecording() || studio::lockedClip(project, *current, false)) return;
    const auto elapsed = std::max(0.0, project.timing().quarterAtTime(session.position()) - current->beat);
    auto form = std::make_unique<MidiEventListView>(*current->pattern, std::fmod(elapsed, current->pattern->beats));
    form->constrainPitch = pitchConstraint(project, *current);
    const auto view = juce::Component::SafePointer<MidiEventListView>(form.get());
    form->submit = [safe = juce::Component::SafePointer<Editor>(this), view, id, revision = project.revision](const MidiPattern& changed) {
        auto* editor = safe.getComponent();
        if (!editor || !view) return false;
        auto clip = editor->findMidiClip(id);
        if (!clip || editor->session.revision() != revision || editor->session.hasRecording())
        {
            view->setStatus("The MIDI pattern changed. Reopen the event list.");
            return false;
        }
        if (changed == *clip->pattern) return true;
        if (changed.notes != clip->pattern->notes)
        {
            clip->drummer.reset();
            clip->band.reset();
            clip->steps.reset();
        }
        clip->pattern = std::make_shared<const MidiPattern>(changed);
        if (!editor->session.editMidiClips({*clip}, {}, revision))
        {
            view->setStatus("Could not update the MIDI events.");
            return false;
        }
        editor->midiEdited();
        return true;
    };
    launchRecordingEdit("MIDI event list", std::move(form));
}

void Editor::importMidiFile(const juce::File& file)
{
    if (const auto error = session.importMidi(file, session.position()); error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    const auto project = session.arrangement();
    timeline.selectMidi(project.midiClips.back().id, static_cast<int>(project.tracks.size()) - 1);
    midiEdited();
    scrollTrackIntoView(timeline.selectedTrack);
    setStatus(trf("Imported {0}.", {file.getFileName()}));
}

void Editor::exportSelectedTrackMidi()
{
    const auto track = selectedTrackData();
    if (!track || !enabledCommand(trackExportMidi))
        return;
    const auto range = session.arrangement().range;
    if (!range.valid())
    {
        chooseMidiFile(true, {}, track->id);
        return;
    }
    juce::AlertWindow::showYesNoCancelBox(juce::MessageBoxIconType::QuestionIcon, tr("Export Track MIDI"),
        tr("Choose the range to export."), tr("Ruler Selection"), tr("Whole Project"), tr("Cancel"), this,
        juce::ModalCallbackFunction::create([safe = juce::Component::SafePointer<Editor>(this), id = track->id, range](int result) {
            if (auto* editor = safe.getComponent(); editor && result > 0)
                editor->chooseMidiFile(true, {}, id, result == 1 ? range : TimeRange{});
        }));
}

void Editor::chooseMidiFile(bool exportFile, std::optional<juce::Uuid> clip, std::optional<juce::Uuid> track, TimeRange range)
{
    using Browser = juce::FileBrowserComponent;
    if (exportFile)
    {
        const auto title = projectDisplayName.isNotEmpty() ? projectDisplayName : projectFile.getFileNameWithoutExtension();
        const auto name = juce::File::createLegalFileName(title).substring(0, 150).trimCharactersAtEnd(" .");
        const auto suggestedFile = userWorkspace::folder(userWorkspace::exports)
            .getChildFile((name.isNotEmpty() ? name : juce::String("uDAW MIDI")) + ".mid");
        choosePath("Export MIDI", suggestedFile, "*.mid",
            Browser::saveMode | Browser::canSelectFiles | Browser::warnAboutOverwriting,
            [clip, track, range](Editor& editor, const juce::File& file) {
                if (!file.hasFileExtension("mid;midi"))
                {
                    editor.setStatus(tr("Use a .mid or .midi extension for MIDI export."));
                    return;
                }
                const auto error = editor.session.exportMidi(file, clip, track, range);
                if (error.isNotEmpty()) editor.setStatus(error);
                else editor.showFileSaved(trf("Exported {0}", {file.getFileName()}), file);
            });
    }
    else
        choosePath("Import MIDI", {}, "*.mid;*.midi", Browser::openMode | Browser::canSelectFiles,
                   [](Editor& editor, const juce::File& file) { editor.importMidiFile(file); });
}
}
