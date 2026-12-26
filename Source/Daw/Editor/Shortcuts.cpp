#include "Editor.h"
#include "ConsoleHost.h"
#include "../CommandPalette.h"
#include "../GuitarTabHeader.h"
#include "../Bounce.h"

namespace studio::app
{
namespace
{
bool requestHeaderMenu(juce::Component& owner)
{
    const auto invoke = [](const auto* header) {
        if (!header || !header->menuRequested) return false;
        header->menuRequested();
        return true;
    };
    return invoke(dynamic_cast<TrackHeader*>(&owner))
        || invoke(dynamic_cast<AutomationLaneHeader*>(&owner))
        || invoke(dynamic_cast<AnalysisLaneHeader*>(&owner))
        || invoke(dynamic_cast<AnalysisLane*>(&owner))
        || invoke(dynamic_cast<TakeLaneHeader*>(&owner))
        || invoke(dynamic_cast<AutoScoreHeader*>(&owner))
        || invoke(dynamic_cast<studio::guitartab::Header*>(&owner));
}
}

bool Editor::showKeyboardMenu()
{
    if (projectOpenJob || isCurrentlyBlockedByAnotherModalComponent() || !hasKeyboardFocus(true)) return false;
    auto* focus = getCurrentlyFocusedComponent();
    if (!focus || !focus->isShowing()) return false;
    for (auto* owner = focus; owner && owner != this; owner = owner->getParentComponent())
    {
        if (dynamic_cast<juce::TextEditor*>(owner) || dynamic_cast<juce::ComboBox*>(owner)) return false;
        if (auto* inserts = dynamic_cast<InsertList*>(owner)) return inserts->showKeyboardMenu();
        if (owner == &timeline || owner == &viewport) break;

        const auto point = focus->getScreenBounds().getIntersection(getScreenBounds()).getCentre();
        const KeyboardMenuAnchor anchor(point);
        if (owner == &pianoRoll || owner == &pianoRoll.noteNames())
        {
            pianoRoll.showKeyboardMenu(point, owner != &pianoRoll);
            return true;
        }
        if (owner == &mixerView) return mixerView.showKeyboardMenu();
        if (auto* folder = dynamic_cast<TrackFolderButton*>(owner); folder && folder->openMenu)
        {
            folder->openMenu();
            return true;
        }
        if (requestHeaderMenu(*owner)) return true;
    }

    // Leave unrelated toolbar, dialog and text controls alone. A click on a
    // lane can transfer keyboard focus to the timeline while retaining its owner.
    if (focus != this && focus != &timeline && focus != &viewport) return false;
    if (auto* lane = focusedLane.getComponent(); lane && lane->isShowing())
    {
        const KeyboardMenuAnchor anchor(lane->getScreenBounds().getCentre());
        if (requestHeaderMenu(*lane)) return true;
    }

    const auto index = timeline.selectedTrack;
    auto* header = masterSelected ? &masterHeader
        : juce::isPositiveAndBelow(index, static_cast<int>(trackHeaders.size()))
            ? trackHeaders[static_cast<size_t>(index)].get() : nullptr;
    const auto visible = viewport.getScreenBounds();
    const auto rowPoint = header ? header->getScreenBounds().getCentre() : visible.getCentre();
    const auto positionAt = [&](double time) {
        return visible.getConstrainedPoint({timeline.localPointToGlobal(juce::Point<int>{timeline.xAt(time), 0}).x, rowPoint.y});
    };
    if (!masterSelected && timeline.hasEditRange())
    {
        showTrackRangeMenu(positionAt(timeline.editRange.start));
        return true;
    }
    if (!masterSelected && timeline.selected >= 0)
    {
        const auto project = session.arrangement();
        if (!juce::isPositiveAndBelow(timeline.selected, static_cast<int>(project.clips.size()))) return false;
        const auto point = positionAt(project.clips[static_cast<size_t>(timeline.selected)].start);
        const KeyboardMenuAnchor anchor(point);
        showClipMenu(point);
        return true;
    }
    if (!masterSelected && timeline.selectedMidi)
    {
        const auto clip = findMidiClip(timeline.selectedMidi);
        if (!clip) return false;
        const auto row = trackIndex(clip->track);
        if (row < 0) return false;
        const auto start = session.arrangement().timing().timeAtQuarter(clip->beat);
        const KeyboardMenuAnchor anchor(positionAt(start));
        showMidiMenu(row, clip->id, start);
        return true;
    }
    const KeyboardMenuAnchor anchor(getScreenBounds().getConstrainedPoint(rowPoint));
    showTrackMenu(masterSelected ? -1 : header ? index : MixerView::backgroundChannel);
    return true;
}

bool Editor::keyPressed(const juce::KeyPress& key)
{
    if (projectOpenJob) return true;
    if (key == juce::KeyPress::escapeKey && consoleIsOpen(consoleWindow) && !consoleWindow->isVisible())
    {
        consoleWindow->closeButtonPressed();
        return true;
    }
    if (isContextMenuKey(key) && !appPreferences.keyBindings.match(shortcuts::fromPress(key)))
        return showKeyboardMenu();
    if (key == juce::KeyPress::escapeKey && bounceJob && bounceJob->renderProject.selectedRender)
    {
        bounceJob->cancelled.store(true, std::memory_order_relaxed);
        setStatus("Cancelling the render...");
        return true;
    }
    if (key == juce::KeyPress::escapeKey && stemSeparationCancel && !findChildWithID("stem-install-progress"))
    {
        stemSeparationCancel->store(true, std::memory_order_relaxed);
        setStatus("Stopping stem separation...");
        return true;
    }
    constexpr auto viewModifiers = shortcuts::ctrl | shortcuts::alt;
    for (size_t i = 0; i < editingViews.size(); ++i)
        if (key == juce::KeyPress('1' + static_cast<int>(i), viewModifiers, 0))
            return recallEditingView(i);
    if (key == juce::KeyPress::escapeKey)
    {
        if (inlineDrag)
        {
            inlineDrag->cancelled = true;
            repaint();
            return true;
        }
        if (timeline.cancelNewTrackClipDrop()) return true;
        if (timeline.hasEditRange()) runCommand(editClearTrackRange);
        else if (timeline.rangeTool || timeline.trimTool != Timeline::AudioTrimTool::select) runCommand(editTrimSelect);
        else return false;
        return true;
    }

    const auto* action = appPreferences.keyBindings.match(shortcuts::fromPress(key));
    if (!action) return false;
    const auto id = action->id;
    if (id == transportPlay || enabledCommand(id))
    {
        runCommand(id);
        return true;
    }
    return id != editDeleteSelection && id != editSelectTrackClips && id != rulerInsertGap && id != transportRetryTake;
}

int Editor::contextualEditCommand(int command)
{
    const auto onTracks = timeline.selected < 0 && timeline.midiSelection().empty() && !timeline.hasEditRange();
    switch (command)
    {
        case helpShortcuts: return appShortcuts; // Keep the original Help command ID as an alias.
        case editCutSelection:
            if (onTracks && enabledCommand(trackCut)) return trackCut;
            return timeline.hasEditRange() ? editCutRange : editCutClips;
        case editCopySelection: return onTracks ? trackCopy : editCopyClip;
        case editPasteSelection: return trackClipboard.empty() ? editPaste : trackPasteAfter;
        case editDuplicateSelection: return onTracks ? trackDuplicate : editDuplicate;
        case editDeleteSelection: return onTracks ? trackRemove : editDelete;
        default: return command;
    }
}

const shortcuts::Profile& Editor::keyBindings() const { return appPreferences.keyBindings; }

juce::String Editor::shortcutTooltip(const char* label, int id) const
{
    const auto hint = shortcuts::menuHint(keyBindings(), id);
    return tr(label) + (hint.isEmpty() ? juce::String{} : " (" + hint + ")");
}

void Editor::updateShortcutTooltips()
{
    play.setTooltip(shortcutTooltip("Play / pause", transportPlay));
    stop.setTooltip(shortcutTooltip("Stop / return to start", transportStop));
    zoomIn.setTooltip(shortcutTooltip("Zoom in horizontally", viewZoomIn));
    zoomOut.setTooltip(shortcutTooltip("Zoom out horizontally", viewZoomOut));
}

juce::String Editor::commandUnavailable(int id)
{
    if (enabledCommand(id)) return {};
    if (projectOpenJob) return tr("Wait for the project to finish opening.");
    if (session.hasRecording()) return tr("Unavailable while recording.");
    switch (id)
    {
        case editSplit: case editWaveformEditor: case editClipOverrides:
            if (timeline.selection().empty() && timeline.midiSelection().empty())
                return tr("Select a clip first.");
            break;
        case editTrackToMidi:
            if (timeline.selectedTrack < 0 || masterSelected) return tr("Select a track first.");
            if (timeline.trackCount() >= 64) return tr("The project already has 64 tracks.");
            if (!stretchBusy) return tr("Select a track with audio clips.");
            break;
        case trackGuitarTabs: case trackMusicScore:
        {
            if (takeFinishThread.joinable()) return tr("Unavailable while recording.");
            if (const auto track = selectedTrackData(); !masterSelected && track && track->isMidi)
            {
                if (track->drumKit) return tr("Select a MIDI track without a drum kit.");
                if (track->frozen) return tr("Unfreeze the track first.");
            }
            return tr("Select a track with unmuted audio or pitched MIDI notes.");
        }
        case trackCleanMidi:
        {
            const auto track = selectedTrackData();
            if (!track || !track->isMidi || track->drumKit) return tr("Select a MIDI track without a drum kit.");
            if (track->frozen) return tr("Unfreeze the track first.");
            if (track->editLock != EditLock::none) return tr("Unlock the track first.");
            break;
        }
        case trackToggleRoll: case trackEditInstrument: case trackSelectInstrument:
            if (const auto track = selectedTrackData(); !track || !track->isMidi) return tr("Select an instrument track.");
            break;
        case trackAdd: case trackAddMidi: case trackAddDrums: case trackAddSynth: case trackAddModular: case trackAddGroup:
            if (timeline.trackCount() >= 64) return tr("The project already has 64 tracks.");
            break;
        case trackRename: case trackSettings: case trackRemove:
        case trackPin: case trackVcaGroups: case trackMute: case trackSolo: case trackArm: case trackMonitor:
            if (timeline.selectedTrack < 0) return tr("Select a track first.");
            break;
        case fileExport: case fileExportStems:
            if (session.snapshot().empty() && session.arrangement().midiClips.empty())
                return tr("Add audio or MIDI clips to export a mix.");
            break;
        default: break;
    }
    return tr("This command is unavailable in the current context.");
}

void Editor::showCommandPalette()
{
    if (!enabledCommand(viewCommandPalette)) return;
    auto content = std::make_unique<CommandPalette>(keyBindings(), [this](int id) { return commandUnavailable(id); },
        [safe = juce::Component::SafePointer<Editor>(this)](int id) {
            if (safe && safe->enabledCommand(id)) safe->runCommand(id);
        }, [this](int id) -> juce::String {
            if (id == trackSettings && masterSelected) return menuCaption("Master settings...");
            if (id == trackPin && checkedCommand(id)) return menuCaption("Unpin tracks");
            if (id == trackToggleRoll && checkedCommand(id)) return menuCaption("Close piano roll");
            return {};
        });
    auto* palette = content.get();
    launchSettingsDialog(std::move(content), *this, tr("Command palette"));
    palette->focusSearch();
}
}
