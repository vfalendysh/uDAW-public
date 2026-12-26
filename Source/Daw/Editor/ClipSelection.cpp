#include "Editor.h"
#include "../ContextMenu.h"
#include "../ClipGrouping.h"
#include "../ClipAutomation.h"
#include "../EditLockChecks.h"

namespace studio::app
{
void Editor::groupClips(bool joining)
{
    const auto project = session.arrangement();
    const auto group = joining ? juce::Uuid() : juce::Uuid::null();
    auto midi = midiSelection(project);
    if (!midi.empty())
    {
        for (auto& clip : midi)
            clip.clipGroup = group;
        if (session.editMidiClips(std::move(midi), {}, project.revision))
            midiEdited();
        return;
    }
    auto audio = audioSelection(project);
    for (auto& [index, clip] : audio)
        clip.clipGroup = group;
    if (session.editClips(audio))
        midiEdited();
}

void Editor::editClip(bool splitting)
{
    if (timeline.hasMixedSelection())
    {
        if (!splitting) copyMixedSelection(true);
        return;
    }
    if (!session.hasRecording())
        if (auto clip = findMidiClip(timeline.selectedMidi))
        {
            if (timeline.midiSelection().size() > 1) editMidiGroup(splitting);
            else if (splitting) splitMidi(*clip);
            else duplicateMidi(*clip);
            return;
        }
    if (!clipEditingAllowed() || session.hasRecording())
        return;
    if (!splitting && timeline.selection().size() > 1)
    {
        const auto selected = audioSelection(session.arrangement());
        std::vector<Clip> clips;
        int firstTrack = selected.front().second.track;
        double lastEnd = 0;
        for (const auto& item : selected)
        {
            firstTrack = std::min(firstTrack, item.second.track);
            lastEnd = std::max(lastEnd, item.second.end());
            clips.push_back(item.second);
        }
        std::vector<int> pasted;
        if (const auto error = session.pasteClips(std::move(clips), firstTrack, lastEnd, pasted, true); error.isNotEmpty())
            setStatus(error);
        else
        {
            timeline.selectMany(std::move(pasted), timeline.selectedTrack);
            midiEdited();
        }
        return;
    }
    std::optional<double> boundary;
    const auto index = splitting ? session.split(timeline.selected, session.position(), timeline.selection(),
                                                 timeline.snapAudioCuts(), &boundary) : session.duplicate(timeline.selected);
    if (index < 0)
    {
        setStatus(splitting ? "Place the playhead inside the selected clip to split."
                            : "The duplicate would extend past the timeline limit.");
        return;
    }
    timeline.selectMany(timeline.suspendClipGroups ? std::vector{index} : groupedAudioClips(session.snapshot(), index),
                        timeline.selectedTrack);
    if (boundary)
    {
        timeline.flashAudioCutCrossing(*boundary);
        setStatus(trf("Split at zero crossing at {0} s.", {juce::String(*boundary, 4)}));
    }
    fitTimeline();
    refreshDirty();
}

void Editor::removeClip()
{
    if (timeline.hasMixedSelection())
    {
        editMixedSelection(Session::MixedClipEdit::remove);
        return;
    }
    if (!session.hasRecording() && !timeline.midiSelection().empty())
    {
        if (session.editMidiClips({}, timeline.midiSelection()))
        {
            timeline.select(-1, timeline.selectedTrack);
            midiEdited();
        }
        else setStatus(studio::unlockPositionMessage);
        return;
    }
    if (timeline.selected < 0 || session.hasRecording())
        return;
    if (!session.removeClips(timeline.selection(), timeline.ripple))
    {
        setStatus(studio::unlockPositionMessage);
        return;
    }
    clearAudition();
    timeline.select(-1, timeline.selectedTrack);
    refreshDirty();
    fitTimeline();
}

void Editor::showTrackRangeMenu(juce::Point<int> pointer)
{
    ContextMenu groups{appPreferences.keyBindings};
    auto& menu = groups.tools();
    groups.clipboard().addItem(editCutRange, "Cut range", enabledCommand(editCutRange));
    groups.clipboard().addItem(editCopyClip, "Copy range", enabledCommand(editCopyClip));
    groups.destructive().addItem(editDelete, "Delete range", enabledCommand(editDelete));
    menu.addItem(editMoveTrackRange, "Move range to playhead", enabledCommand(editMoveTrackRange));
    menu.addSeparator();
    menu.addItem(editSplit, "Split at range edges", enabledCommand(editSplit));
    menu.addItem(editTrimRange, "Trim clips to range", enabledCommand(editTrimRange));
    menu.addItem(editSilenceRange, "Silence range", enabledCommand(editSilenceRange));
    menu.addSeparator();
    menu.addItem(editBounceDryRange, "Bounce dry range to new track", enabledCommand(editBounceDryRange));
    menu.addItem(editBounceProcessedRange, "Render selected paths...", enabledCommand(editBounceProcessedRange));
    menu.addItem(editRepairSpectrum, "Spectral repair...", enabledCommand(editRepairSpectrum));
    menu.addItem(editRecordingCleanup, "Recording cleanup...", enabledCommand(editRecordingCleanup));
    menu.addSeparator();
    groups.visibility().addItem(editClearTrackRange, "Clear edit range", enabledCommand(editClearTrackRange));
    groups.build().showMenuAsync(juce::PopupMenu::Options{}.withTargetScreenArea({pointer.x, pointer.y, 1, 1}),
        [safe = juce::Component::SafePointer<Editor>(this), range = timeline.editRange,
         tracks = timeline.trackSelection(), revision = session.revision()](int command) {
            if (auto* editor = safe.getComponent(); editor && command != 0 && editor->session.revision() == revision &&
                editor->timeline.editRange == range && editor->timeline.trackSelection() == tracks && editor->enabledCommand(command))
                editor->runCommand(command);
        });
}

void Editor::applyTrackRange(Session::RangeEdit action, std::optional<double> destination)
{
    if (!timeline.hasEditRange()) return;
    Session::RangeClipboard copied;
    if (const auto error = session.editTrackRange(timeline.editRange, timeline.rangeTracks, action, &copied,
                                                   destination.value_or(session.position()));
        error.isNotEmpty())
    {
        setStatus(error);
        return;
    }
    if (!copied.empty())
    {
        trackClipboard = {};
        rangeClipboard = std::move(copied);
        clipboard.clear();
        midiClipboard.reset();
    }
    if (action == Session::RangeEdit::copy)
    {
        setStatus("Copied the track range.");
        return;
    }
    timeline.clearEditRange();
    midiEdited();
}

std::vector<MidiClip> Editor::midiSelection(const Arrangement& project) const
{
    std::vector<MidiClip> clips;
    if (timeline.midiSelection().empty()) return clips;
    clips.reserve(timeline.midiSelection().size());
    for (const auto& clip : project.midiClips)
        if (timeline.isMidiClipSelected(clip.id))
            clips.push_back(clip);
    return clips;
}

std::pair<Session::RangeClipboard, int> Editor::midiRangeClipboard(const Arrangement& project, std::vector<MidiClip> clips)
{
    Session::RangeClipboard result;
    if (clips.empty()) return {std::move(result), -1};
    const auto firstBeat = std::min_element(clips.begin(), clips.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; })->beat;
    auto firstTrack = static_cast<int>(project.tracks.size());
    for (auto& clip : clips)
    {
        const auto track = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& item) { return item.id == clip.track; });
        if (track == project.tracks.end()) return {Session::RangeClipboard{}, -1};
        const auto row = static_cast<int>(track - project.tracks.begin());
        firstTrack = std::min(firstTrack, row);
        result.midiAutomation.push_back(studio::clipAutomationSpan(clip));
        clip.beat -= firstBeat;
        result.midi.push_back({row, std::move(clip)});
    }
    for (auto& item : result.midi) item.trackOffset -= firstTrack;
    return {std::move(result), firstTrack};
}

void Editor::editMidiGroup(bool splitting)
{
    const auto project = session.arrangement();
    auto clips = midiSelection(project);
    if (clips.empty()) return;
    if (splitting)
    {
        const auto beat = project.timing().quarterAtTime(session.position());
        std::vector<MidiClip> edits;
        for (const auto& clip : clips)
        {
            if (beat - clip.beat < MidiPattern::minimumLength || clip.end() - beat < MidiPattern::minimumLength)
                continue;
            auto left = sliceMidiClip(clip, clip.beat, beat, clip.beat, true);
            auto right = sliceMidiClip(clip, beat, clip.end(), beat, false);
            if (!left || !right)
            {
                setStatus("The MIDI range exceeds the event limit.");
                return;
            }
            edits.push_back(std::move(*left));
            edits.push_back(std::move(*right));
        }
        if (edits.empty())
        {
            setStatus("Place the playhead inside a selected MIDI pattern to split.");
            return;
        }
        if (session.editMidiClips(std::move(edits), {}, project.revision)) midiEdited();
        return;
    }
    const auto end = std::max_element(clips.begin(), clips.end(), [](const auto& a, const auto& b) { return a.end() < b.end(); })->end();
    auto [copied, row] = midiRangeClipboard(project, std::move(clips));
    if (const auto error = session.pasteTrackRange(std::move(copied), row, project.timing().timeAtQuarter(end)); error.isNotEmpty())
        setStatus(error);
    else
        midiEdited();
}

void Editor::copyClipProperties()
{
    const auto clips = session.snapshot();
    const auto index = timeline.selected;
    if (!juce::isPositiveAndBelow(index, static_cast<int>(clips.size()))) return;
    copiedClipProperties.emplace(clips[static_cast<size_t>(index)]);
    setStatus("Copied clip properties.");
}

void Editor::pasteClipProperties()
{
    if (!copiedClipProperties || !clipEditingAllowed()) return;
    auto edits = audioSelection(session.arrangement());
    for (auto& [index, clip] : edits) copiedClipProperties->apply(clip);
    if (session.editClips(edits))
    {
        midiEdited();
        setStatus("Pasted clip properties.");
    }
}

void Editor::copyClip()
{
    if (timeline.hasMixedSelection())
    {
        copyMixedSelection(false);
        return;
    }
    if (timeline.midiSelection().size() > 1)
    {
        const auto project = session.arrangement();
        trackClipboard = {};
        rangeClipboard = midiRangeClipboard(project, midiSelection(project)).first;
        clipboard.clear();
        midiClipboard.reset();
        setStatus("Copied MIDI patterns.");
        return;
    }
    if (auto clip = findMidiClip(timeline.selectedMidi))
    {
        trackClipboard = {};
        rangeClipboard = {};
        midiClipboard = std::move(clip);
        clipboard.clear();
        setStatus("Copied MIDI pattern.");
        return;
    }
    const auto clips = session.snapshot();
    if (!juce::isPositiveAndBelow(timeline.selected, static_cast<int>(clips.size())))
        return;
    std::vector<Clip> copied;
    for (const auto index : timeline.selection())
        copied.push_back(clips[static_cast<size_t>(index)]);
    trackClipboard = {};
    rangeClipboard = {};
    setStatus(copied.size() == 1 ? tr("Copied clip.") : trf("Copied {0} clips.", {juce::String(copied.size())}));
    clipboard = std::move(copied);
    midiClipboard.reset();
}

bool Editor::mixedSelectionEditable(bool position) const
{
    if (session.hasRecording()) return false;
    const auto project = session.arrangement();
    const auto audio = audioSelection(project);
    const auto midi = midiSelection(project);
    return !audio.empty() && !midi.empty() &&
        std::none_of(audio.begin(), audio.end(), [&](const auto& item) {
            return project.tracks[static_cast<size_t>(item.second.track)].frozen || studio::lockedClip(project, item.second, position);
        }) && std::none_of(midi.begin(), midi.end(), [&](const auto& clip) { return studio::lockedClip(project, clip, position); });
}

bool Editor::applyMixedSelection(const Arrangement& project, const std::vector<std::pair<int, Clip>>& audio,
                          const std::vector<MidiClip>& midi, Session::MixedClipEdit action)
{
    if (!session.editMixedClips(audio, midi, action, project.revision, timeline.ripple)) return false;
    if (action == Session::MixedClipEdit::remove) timeline.select(-1, timeline.selectedTrack);
    midiEdited();
    return true;
}

void Editor::editMixedSelection(Session::MixedClipEdit action, double delta)
{
    const auto project = session.arrangement();
    auto audio = audioSelection(project);
    auto midi = midiSelection(project);
    if (action == Session::MixedClipEdit::mute)
    {
        const bool mute = std::any_of(audio.begin(), audio.end(), [](const auto& item) { return !item.second.muted; }) ||
                          std::any_of(midi.begin(), midi.end(), [](const auto& clip) { return !clip.muted; });
        for (auto& item : audio) item.second.muted = mute;
        for (auto& clip : midi) clip.muted = mute;
    }
    else if (action == Session::MixedClipEdit::move)
    {
        const auto timing = project.timing();
        for (auto& item : audio) item.second.start += delta;
        for (auto& clip : midi) clip.beat = timing.quarterAtTime(timing.timeAtQuarter(clip.beat) + delta);
    }
    if (!applyMixedSelection(project, audio, midi, action))
        setStatus(action == Session::MixedClipEdit::move ? "The nudge would move clips outside the timeline." :
                                                          "The selected clips could not be edited.");
}

void Editor::copyMixedSelection(bool duplicate, bool cut)
{
    const auto project = session.arrangement();
    const auto audio = audioSelection(project);
    const auto midi = midiSelection(project);
    if (audio.empty() || midi.empty()) return;
    const auto timing = project.timing();
    double first = Session::maxTime, end = 0;
    int row = timeline.trackCount();
    Session::RangeClipboard copy;
    for (const auto& item : audio)
    {
        const auto& clip = item.second;
        first = std::min(first, clip.start);
        end = std::max(end, clip.end());
        row = std::min(row, clip.track);
        copy.audio.push_back(clip);
        copy.audioAutomation.push_back(studio::clipAutomationSpan(project, clip));
    }
    for (const auto& clip : midi)
    {
        const auto clipRow = trackIndex(clip.track);
        if (clipRow < 0) return;
        first = std::min(first, timing.timeAtQuarter(clip.beat));
        end = std::max(end, timing.timeAtQuarter(clip.end()));
        row = std::min(row, clipRow);
        copy.midi.push_back({clipRow, clip});
        copy.midiAutomation.push_back(studio::clipAutomationSpan(clip));
    }
    const auto firstBeat = timing.quarterAtTime(first);
    for (auto& clip : copy.audio)
    {
        clip.start -= first;
        clip.track -= row;
        clip.lane = 0;
    }
    for (auto& clip : copy.midi)
    {
        clip.clip.beat = std::max(0.0, clip.clip.beat - firstBeat);
        clip.trackOffset -= row;
    }
    if (duplicate)
    {
        const auto error = session.pasteTrackRange(std::move(copy), row, end);
        if (error.isNotEmpty()) setStatus(error);
        else midiEdited();
        return;
    }
    if (cut && !applyMixedSelection(project, audio, midi, Session::MixedClipEdit::remove))
    {
        setStatus("The selected clips could not be edited.");
        return;
    }
    if (cut) timeline.select(-1, row);
    trackClipboard = {};
    clipboard.clear();
    midiClipboard.reset();
    rangeClipboard = std::move(copy);
    setStatus(cut ? "Cut selected clips." : "Copied selected clips.");
}

void Editor::cutClipSelection()
{
    if (timeline.hasMixedSelection())
        copyMixedSelection(false, true);
    else
    {
        copyClip();
        removeClip();
    }
}

void Editor::showMixedClipMenu(juce::Point<int> pointer)
{
    ContextMenu groups{appPreferences.keyBindings};
    auto& menu = groups.tools();
    groups.clipboard().addItem(editCutClips, "Cut clips", enabledCommand(editCutClips));
    groups.clipboard().addItem(editCopyClip, "Copy clips", enabledCommand(editCopyClip));
    groups.clipboard().addItem(editPaste, pasteLabel(), enabledCommand(editPaste));
    groups.clipboard().addItem(editDuplicate, "Duplicate clips", enabledCommand(editDuplicate));
    menu.addItem(editGroupClips, "Group clips", enabledCommand(editGroupClips));
    menu.addItem(editUngroupClips, "Ungroup clips", enabledCommand(editUngroupClips));
    groups.primary().addItem(editMuteClip, "Mute / unmute clips", enabledCommand(editMuteClip));
    groups.destructive().addItem(editDelete, "Delete clips", enabledCommand(editDelete));
    groups.build().showMenuAsync(juce::PopupMenu::Options{}.withTargetScreenArea({pointer.x, pointer.y, 1, 1}),
        [safe = juce::Component::SafePointer<Editor>(this), revision = session.revision(),
         audio = timeline.selection(), midi = timeline.midiSelection()](int action) {
            if (auto* editor = safe.getComponent(); editor && action != 0 && editor->session.revision() == revision &&
                editor->timeline.selection() == audio && editor->timeline.midiSelection() == midi && editor->enabledCommand(action))
                editor->runCommand(action);
        });
}
}
