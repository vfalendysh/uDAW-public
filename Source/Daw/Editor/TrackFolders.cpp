#include "Editor.h"
#include "../ContextMenu.h"

namespace studio::app
{
bool Editor::folderHasTracks(const TrackFolder& folder) const
{
    for (int row = 0; row < timeline.trackCount(); ++row)
        if (folder.contains(timeline.trackId(row))) return true;
    return false;
}

void Editor::applyTrackFolders(std::vector<TrackFolder> folders)
{
    session.syncTrackFolders(folders);
    timeline.updateFolders(std::move(folders));
    fitTimeline();
    updateControls();
    rememberProjectPanels();
}

bool Editor::moveTrackToFolder(const juce::Uuid& track, std::optional<juce::Uuid> destination,
                       const juce::String& newFolderName)
{
    const auto row = trackIndex(track);
    if (row < 0 || session.hasRecording()) return false;
    auto folders = timeline.folders();
    if (newFolderName.isNotEmpty())
    {
        if (!timeline.canCreateFolder()) return false;
        destination = juce::Uuid();
        folders.push_back({*destination, newFolderName, {}});
    }
    const auto current = std::find_if(folders.begin(), folders.end(), [&](const auto& folder) { return folder.contains(track); });
    const auto next = std::find_if(folders.begin(), folders.end(), [&](const auto& folder) { return folder.id == destination; });
    if ((destination && next == folders.end()) || current == next) return false;
    if (current != folders.end()) std::erase(current->members, track);
    if (next != folders.end())
    {
        next->members.push_back(track);
        next->collapsed = false;
    }
    applyTrackFolders(std::move(folders));
    if (!timeline.trackHidden(row)) scrollTrackIntoView(row);
    return true;
}

bool Editor::addEmptyTrackFolder(const juce::String& name)
{
    if (name.isEmpty() || session.hasRecording() || !timeline.canCreateFolder()) return false;
    auto folders = timeline.folders();
    folders.push_back({juce::Uuid(), name, {}});
    applyTrackFolders(std::move(folders));
    return true;
}

void Editor::createTrackFolder(std::optional<juce::Uuid> track)
{
    if (!enabledCommand(trackCreateFolder)) return;
    promptText("New track folder", "Folder name", {}, 116, {},
        [safe = juce::Component::SafePointer<Editor>(this), track](const juce::String& name) {
            if (auto* editor = safe.getComponent())
            {
                if (track) editor->moveTrackToFolder(*track, std::nullopt, name);
                else if (editor->addEmptyTrackFolder(name))
                    editor->viewport.setViewPosition(editor->viewport.getViewPositionX(), 0);
            }
        });
}

void Editor::showLinkedComps()
{
    if (!enabledCommand(trackLinkedComps)) return;
    const auto track = *selectedTrackData();
    const auto project = session.arrangement();
    const auto found = project.trackAlternatives.find(track.id);
    const auto choices = found == project.trackAlternatives.end() ? TrackAlternatives{} : found->second;
    const auto canSave = !track.editGroup.isNull() && std::count_if(project.tracks.begin(), project.tracks.end(), [&](const auto& peer) {
        return peer.acceptsAudio() && peer.editGroup == track.editGroup;
    }) > 1;
    DawMenu menu{appPreferences.keyBindings}, remove{appPreferences.keyBindings};
    menu.addItem(1, "Save current comp version...", canSave);
    menu.addSeparator();
    for (size_t index = 0; index < choices.stored.size(); ++index)
    {
        const auto& choice = choices.stored[index];
        if (choice.compGroup.isNull()) continue;
        if (choice.compGroup == track.editGroup)
            menu.addItem(10 + static_cast<int>(index), choice.name, canSave);
        remove.addItem(100 + static_cast<int>(index), choice.name);
    }
    if (remove.getNumItems() > 0) menu.addSubMenu("Remove saved comp version", remove);
    const juce::Component::SafePointer<Editor> safe(this);
    menu.showMenuAsync({}, [safe, choices, id = track.id, revision = project.revision](int action) {
        if (!safe || action == 0 || safe->session.revision() != revision || safe->session.hasRecording()) return;
        if (action == 1)
        {
            safe->promptText("Save current comp version", "Comp version name", {}, 120, {},
                [safe, id, revision](const juce::String& name) {
                    if (!safe || safe->session.revision() != revision || name.isEmpty()) return;
                    const auto error = safe->session.saveLinkedComp(id, name);
                    if (error.isEmpty()) safe->midiEdited();
                    safe->setStatus(error.isEmpty() ? tr("Saved the linked comp version.") : error);
                });
            return;
        }
        if (action >= 100)
        {
            if (safe->session.removeLinkedComp(id, static_cast<size_t>(action - 100)))
            {
                safe->midiEdited();
                safe->setStatus("Removed the linked comp version.");
            }
            return;
        }
        const auto index = action - 10;
        if (!juce::isPositiveAndBelow(index, choices.stored.size())) return;
        const auto error = safe->session.recallLinkedComp(id, choices.stored[static_cast<size_t>(index)].name);
        if (error.isEmpty())
        {
            safe->clearAudition();
            safe->timeline.select(-1, safe->trackIndex(id));
            safe->midiEdited();
        }
        safe->setStatus(error.isEmpty() ? tr("Recalled the linked comp version.") : error);
    });
}

void Editor::showTrackAlternatives(int requestedRow, bool fromTakeBadge)
{
    const auto project = session.arrangement();
    const auto row = requestedRow >= 0 ? requestedRow : timeline.selectedTrack;
    if (!juce::isPositiveAndBelow(row, static_cast<int>(project.tracks.size()))) return;
    const auto& track = project.tracks[static_cast<size_t>(row)];
    const auto found = project.trackAlternatives.find(track.id);
    const auto choices = found == project.trackAlternatives.end() ? TrackAlternatives{} : found->second;
    const auto canAdd = choices.stored.size() < TrackAlternatives::maximumStored && track.editLock == EditLock::none;
    DawMenu menu{appPreferences.keyBindings};
    constexpr int toggleLanes = 4, manageLanes = 5, firstVersion = 11;
    constexpr int removeVersion = firstVersion + static_cast<int>(TrackAlternatives::maximumStored);
    menu.addSectionHeader(tr(choices.recordingTakeCount() > 0 ? "Recorded takes" : "Track alternatives"));
    menu.addItem(10, choices.activeName, false, true);
    for (size_t index = 0; index < choices.stored.size(); ++index)
        if (choices.stored[index].compGroup.isNull())
            menu.addItem(firstVersion + static_cast<int>(index), choices.stored[index].name, track.editLock == EditLock::none);
    menu.addSeparator();
    menu.addItem(1, "New empty alternative...", canAdd);
    menu.addItem(2, "Duplicate current alternative...", canAdd);
    menu.addItem(3, "Rename current alternative...");
    if (fromTakeBadge && timeline.takeLaneCount(row) > 0)
    {
        menu.addItem(toggleLanes, timeline.showsTakes(row) ? "Hide take lanes" : "Show take lanes");
        menu.addItem(manageLanes, "Manage takes...");
    }
    if (!choices.stored.empty())
    {
        DawMenu remove{appPreferences.keyBindings};
        for (size_t index = 0; index < choices.stored.size(); ++index)
            if (choices.stored[index].compGroup.isNull())
                remove.addItem(removeVersion + static_cast<int>(index), choices.stored[index].name);
        if (remove.getNumItems() > 0) menu.addSubMenu("Remove stored alternative", remove);
    }
    menu.showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), id = track.id,
                           activeName = choices.activeName, revision = project.revision](int action) {
        auto* editor = safe.getComponent();
        if (!editor || action == 0 || editor->session.revision() != revision || editor->session.hasRecording()) return;
        if (action == toggleLanes || action == manageLanes)
        {
            const auto row = editor->trackIndex(id);
            if (row < 0) return;
            if (action == toggleLanes) editor->toggleInlineTakes(row);
            else
            {
                editor->selectTrack(row);
                editor->showTakePicker();
            }
            return;
        }
        if (action >= removeVersion)
        {
            if (editor->session.removeTrackAlternative(id, static_cast<size_t>(action - removeVersion))) editor->midiEdited();
            return;
        }
        if (action >= firstVersion)
        {
            if (const auto error = editor->session.chooseTrackAlternative(id, static_cast<size_t>(action - firstVersion)); error.isNotEmpty())
                editor->setStatus(error);
            else
            {
                editor->clearAudition();
                editor->timeline.select(-1, editor->trackIndex(id));
                editor->midiEdited();
            }
            return;
        }
        if (action < 1 || action > 3) return;
        editor->promptText(action == 3 ? "Rename current alternative" : action == 2 ? "Duplicate current alternative" : "New empty alternative",
            "Alternative name", action == 3 ? activeName : juce::String{}, 120, {},
            [safe, id, action, revision](const juce::String& name) {
                auto* current = safe.getComponent();
                if (!current || current->session.revision() != revision) return;
                if (action == 3)
                {
                    if (current->session.renameTrackAlternative(id, name)) current->midiEdited();
                    else if (name.isNotEmpty()) current->setStatus("Choose a unique alternative name.");
                    return;
                }
                if (const auto error = current->session.createTrackAlternative(id, name, action == 1); error.isNotEmpty())
                    current->setStatus(error);
                else
                {
                    current->timeline.select(-1, current->trackIndex(id));
                    current->midiEdited();
                }
            });
    });
}

void Editor::toggleTrackFolder(const juce::Uuid& id)
{
    auto folders = timeline.folders();
    const auto match = [&](const auto& folder) { return folder.id == id; };
    const auto folder = std::find_if(folders.begin(), folders.end(), match);
    if (folder == folders.end() || !folderHasTracks(*folder)) return;
    folder->collapsed = !folder->collapsed;
    if (folder->collapsed)
    {
        if (pianoRollOwner && folder->contains(*pianoRollOwner)) closePianoRoll();
        const auto selected = timeline.selectedTrack;
        if (juce::isPositiveAndBelow(selected, timeline.trackCount()) && folder->contains(timeline.trackId(selected)))
            timeline.select(-1);
    }
    applyTrackFolders(std::move(folders));
}

void Editor::removeTrackFolder(const juce::Uuid& id)
{
    if (!session.removeTrackFolder(id, timeline.folders())) return;
    if (auto folders = session.arrangement().folderHistory)
    {
        applyTrackFolders(std::move(*folders));
        refreshDirty();
    }
}

void Editor::showTrackFolderMenu(const juce::Uuid& id)
{
    const auto& folders = timeline.folders();
    const auto folder = std::find_if(folders.begin(), folders.end(), [&](const auto& item) { return item.id == id; });
    if (folder == folders.end()) return;
    const auto hasTracks = folderHasTracks(*folder);
    const auto editing = !session.hasRecording();
    ContextMenu groups{appPreferences.keyBindings};
    groups.primary().addItem(1, folder->collapsed ? "Expand track folder" : "Collapse track folder", hasTracks);
    groups.primary().addItem(2, "Select folder tracks", hasTracks);
    DawMenu sizes{appPreferences.keyBindings};
    sizes.addItem(9, "Super compact", editing, folder->size == TrackFolder::Size::superCompact);
    sizes.addItem(8, "Compact", editing, folder->size == TrackFolder::Size::compact);
    sizes.addItem(7, "Standard", editing, folder->size == TrackFolder::Size::standard);
    groups.properties().addSubMenu("Folder size", std::move(sizes));
    groups.properties().addItem(5, "Rename track folder...", editing);
    groups.destructive().addItem(6, "Remove track folder", editing);
    groups.build().showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), id](int action) {
        auto* editor = safe.getComponent();
        if (!editor || action == 0 || editor->projectOpenJob) return;
        if (action == 1) { editor->toggleTrackFolder(id); return; }
        auto updated = editor->timeline.folders();
        const auto find = [&](const auto& item) { return item.id == id; };
        const auto target = std::find_if(updated.begin(), updated.end(), find);
        if (target == updated.end()) return;
        if (action == 2) { editor->timeline.selectTracks(target->members); return; }
        if (editor->session.hasRecording()) return;
        if (action == 5)
        {
            editor->promptText("Rename track folder", "Folder name", target->name, 116, {},
                [safe, id](const juce::String& name) {
                    if (auto* current = safe.getComponent(); current && !current->session.hasRecording())
                    {
                        auto entries = current->timeline.folders();
                        if (auto match = std::find_if(entries.begin(), entries.end(), [&](const auto& item) { return item.id == id; });
                            match != entries.end())
                        {
                            match->name = name;
                            current->applyTrackFolders(std::move(entries));
                        }
                    }
                });
            return;
        }
        if (action >= 7 && action <= 9)
            target->size = static_cast<TrackFolder::Size>(action - 7);
        else if (action == 6)
            return editor->removeTrackFolder(id);
        else return;
        editor->applyTrackFolders(std::move(updated));
    });
}
}
