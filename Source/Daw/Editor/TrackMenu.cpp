#include "Editor.h"
#include "../AutomationTargets.h"
#include "../ContextMenu.h"
#include "../CommandPalette.h"

namespace studio::app
{
namespace
{
constexpr int compactMix = 4100, normalMix = 4101, compactStrip = 4102, normalStrip = 4103, hideMix = 4104;
constexpr int touchPluginParameter = 4107, configureReference = 4108, findLane = 4109;
constexpr int routeFirst = 4000, moveToRoot = 4200, moveToNewFolder = 4201, folderFirst = 4210;
constexpr int pluginParameterFirst = 5000;

bool usesTrackSelection(int command)
{
    switch (command)
    {
        case trackDuplicate: case trackDuplicateSettings: case trackRemove:
        case trackRename: case trackColourCommand: case trackMoveUp: case trackMoveDown:
        case trackCut: case trackCopy: case trackPasteBefore: case trackPasteAfter:
        case trackMoveBlock: case trackHide: case trackPin:
        case trackUnlock: case trackLockPosition: case trackLockAll:
            return true;
        default:
            return false;
    }
}

using PluginLanes = std::vector<std::pair<PluginLaneKey, PluginTimelineLane>>;

// Prefix each parameter with its device to keep this list one flyout deep.
// Include saved lanes even when their device is offline.
void addPluginLanes(DawMenu& tools, PluginLanes& pluginParameters, const Track& track,
                    int index, Timeline& timeline, const shortcuts::Profile& keys, bool editing)
{
    DawMenu parameters{keys};
    bool livePlugin = false;
    for (int insert = -1; insert < static_cast<int>(track.plugins.size()); ++insert)
    {
        const auto* slot = pluginAutomationSlot(track, insert);
        if (!slot) continue;
        auto available = slot->live ? slot->live->automatableParameters() : std::vector<PluginRuntime::Parameter>{};
        livePlugin |= slot->live != nullptr;
        for (const auto& lane : slot->timelineLanes)
            if (std::none_of(available.begin(), available.end(), [&](const auto& item) { return item.id == lane.id; }))
                available.push_back({lane.id, lane.name, lane.baseline});
        for (const auto& lane : slot->automation)
            if (!lane.points.empty() && std::none_of(available.begin(), available.end(), [&](const auto& item) { return item.id == lane.id; }))
            {
                const auto visibleLane = std::find_if(slot->timelineLanes.begin(), slot->timelineLanes.end(),
                    [&](const auto& item) { return item.id == lane.id; });
                available.push_back({lane.id, visibleLane == slot->timelineLanes.end() ? lane.id : visibleLane->name,
                                     lane.points.front().value});
            }
        for (const auto& parameter : available)
        {
            const auto shown = !timeline.pluginLaneBounds(index, insert, parameter.id).isEmpty();
            const auto id = pluginParameterFirst + static_cast<int>(pluginParameters.size());
            parameters.addItem(id, slot->name + " / " + parameter.name, editing, shown);
            pluginParameters.emplace_back(makePluginLaneKey(track, insert, parameter.id),
                                          PluginTimelineLane{parameter.id, parameter.name, parameter.value});
        }
    }
    if (pluginParameters.size() == 1 && !livePlugin)
    {
        juce::PopupMenu::MenuItemIterator item(parameters);
        if (item.next())
            static_cast<juce::PopupMenu&>(tools).addItem(item.getItem());
        return;
    }
    if (pluginParameters.empty())
    {
        if (livePlugin) tools.addItem(touchPluginParameter, "Show next touched parameter", editing);
        return;
    }
    if (livePlugin)
    {
        parameters.addSeparator();
        parameters.addItem(touchPluginParameter, "Show next touched parameter", editing);
    }
    tools.addSubMenu("Plug-in parameters", std::move(parameters));
}
}

void Editor::addProjectTrackActions(DawMenu& menu, bool background, bool fromMixer)
{
    if (background)
    {
        DawMenu add{appPreferences.keyBindings};
        add.addItem(trackAdd, "Audio track", enabledCommand(trackAdd));
        add.addItem(trackAddMidi, "Instrument track", enabledCommand(trackAddMidi));
        add.addItem(trackAddDrums, "Drums", enabledCommand(trackAddDrums));
        add.addItem(trackAddSynth, "Synth track", enabledCommand(trackAddSynth));
        add.addItem(trackAddModular, "Modular synth track", enabledCommand(trackAddModular));
        add.addItem(trackAddGroup, "Group bus", enabledCommand(trackAddGroup));
        menu.addSubMenu("Add track", add);
        if (!fromMixer) menu.addItem(pasteTrackAtEndItem, "Paste track", enabledCommand(trackPasteAfter));
    }
    if (!fromMixer)
    {
        menu.addItem(trackCreateFolder, "New track folder...", enabledCommand(trackCreateFolder));
        menu.addItem(viewShowAllTracks, "Show all tracks", enabledCommand(viewShowAllTracks));
    }
    if (!fromMixer || !background) menu.addItem(trackMerge, "Merge tracks...", enabledCommand(trackMerge));
    menu.addItem(trackRhythmLoops, "Rhythm loops...", enabledCommand(trackRhythmLoops));
}

void Editor::addGlobalTrackActions(UiMenu& menu)
{
    DawMenu sizes{appPreferences.keyBindings};
    sizes.addItem(viewSuperCompactTracks, "Super compact", enabledCommand(viewSuperCompactTracks), checkedCommand(viewSuperCompactTracks));
    sizes.addItem(viewCompactTracks, "Compact", enabledCommand(viewCompactTracks), checkedCommand(viewCompactTracks));
    sizes.addItem(viewOptimalTrackHeights, "Standard", enabledCommand(viewOptimalTrackHeights), checkedCommand(viewOptimalTrackHeights));
    sizes.addItem(viewExpandTracks, "Expanded", enabledCommand(viewExpandTracks), checkedCommand(viewExpandTracks));
    menu.addSubMenu("All track sizes", sizes);
    DawMenu automation{appPreferences.keyBindings};
    automation.addItem(viewShowAutomation, "Show all automation lanes", enabledCommand(viewShowAutomation));
    automation.addItem(viewHideAutomation, "Hide all automation lanes", enabledCommand(viewHideAutomation));
    automation.addItem(viewCompactAutomation, "Compact all automation lanes", enabledCommand(viewCompactAutomation));
    automation.addItem(viewExpandAutomation, "Expand all automation lanes", enabledCommand(viewExpandAutomation));
    menu.addSubMenu("All automation lanes", automation);
}

bool Editor::runGlobalTrackMenuCommand(int command)
{
    if (command != viewSuperCompactTracks && command != viewCompactTracks &&
        command != viewOptimalTrackHeights && command != viewExpandTracks &&
        (command < viewShowAutomation || command > viewExpandAutomation)) return false;
    if (enabledCommand(command)) runCommand(command);
    return true;
}

void Editor::showAnalysisMenu(const juce::Uuid& id)
{
    if (!analysisLanes.contains(id)) return;
    if (id.isNull()) selectMixerChannel(-1);
    else if (const auto row = trackIndex(id); row >= 0) selectTrack(row);
    else return;
    ContextMenu groups{appPreferences.keyBindings};
    groups.primary().addItem(trackAnalysisCommand, "Hide analysis", enabledCommand(trackAnalysisCommand));
    groups.build().showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), id](int result) {
        if (auto* editor = safe.getComponent(); editor && result == trackAnalysisCommand &&
            editor->analysisLanes.contains(id) && editor->enabledCommand(result))
            editor->toggleAnalysis(id);
    });
}

void Editor::showTrackMenu(int index, bool fromMixer)
{
    const auto project = session.arrangement();
    const auto& tracks = project.tracks;
    const bool trackHit = juce::isPositiveAndBelow(index, static_cast<int>(tracks.size()));
    const bool masterHit = index == -1;
    const auto& keys = appPreferences.keyBindings;
    ContextMenu groups{keys};
    auto& primary = groups.primary();
    auto& tools = groups.tools();
    auto& properties = groups.properties();
    auto& visibility = groups.visibility();
    std::optional<juce::Uuid> target;
    PluginLanes pluginParameters;
    std::vector<CommandPalette::Choice> laneChoices;
    std::vector<juce::Uuid> routes, folderDestinations;
    const auto addTrackClipboard = [&](DawMenu& items) {
        const auto multiple = timeline.hasMultipleTracksSelected();
        items.addItem(trackCut, multiple ? "Cut tracks" : "Cut track", enabledCommand(trackCut));
        items.addItem(trackCopy, multiple ? "Copy tracks" : "Copy track", enabledCommand(trackCopy));
        items.addItem(trackPasteBefore, "Paste tracks before selection", enabledCommand(trackPasteBefore));
        items.addItem(trackPasteAfter, "Paste tracks after selection", enabledCommand(trackPasteAfter));
        items.addItem(trackDuplicate, multiple ? "Duplicate selected tracks" : "Duplicate track",
                      enabledCommand(trackDuplicate));
        items.addItem(trackDuplicateSettings, "Duplicate settings only", enabledCommand(trackDuplicateSettings));
    };
    const auto addAutomation = [&](int row, bool addLanes) {
        const auto master = row == Session::masterAutomationRow;
        ContextMenu automation{keys};
        if (!master)
        {
            automation.primary().addItem(trackHostMacros, "Host macros...", enabledCommand(trackHostMacros));
            automation.primary().addItem(trackHostModulation, "Host modulation...", enabledCommand(trackHostModulation));
        }
        if (addLanes)
        {
            for (size_t action = 0; action < automationLaneActions.size(); ++action)
            {
                const auto operation = static_cast<AutomationLaneAction>(action);
                DawMenu lanes{keys};
                bool any = false;
                for (const auto parameter : automationLaneOrder)
                {
                    if (master && parameter != AutomationParameter::gain && parameter != AutomationParameter::balance)
                        continue;
                    const auto command = automationLaneCommand(operation, parameter);
                    const auto enabled = automationLaneCommandEnabled(command, row);
                    const auto field = static_cast<size_t>(parameter) % automationParametersPerStage;
                    const auto stage = static_cast<size_t>(automationStage(parameter));
                    const auto name = juce::String(automationParameterNames[field]);
                    if (!master && field == 0 && lanes.getNumItems() > 0) lanes.addSeparator();
                    const auto label = menuCaption(master ? name :
                        juce::String(automationStageNames[stage]) + " " + name.toLowerCase());
                    lanes.addItem(command, label, enabled);
                    if (enabled && (operation == AutomationLaneAction::add || operation == AutomationLaneAction::show))
                        laneChoices.push_back({command, label, menuCaption(automationLaneActions[action])});
                    any |= enabled;
                }
                auto& group = operation == AutomationLaneAction::remove ? automation.destructive() : automation.tools();
                group.addSubMenu(menuCaption(automationLaneActions[action]), std::move(lanes), any);
            }
            for (size_t i = 0; i < pluginParameters.size(); ++i)
            {
                const auto& [key, lane] = pluginParameters[i];
                if (!timeline.pluginLaneBounds(row, key.insert, key.parameter, key.slot).isEmpty()) continue;
                if (const auto* slot = pluginAutomationSlot(tracks[static_cast<size_t>(row)], key.insert))
                    laneChoices.push_back({pluginParameterFirst + static_cast<int>(i), lane.name,
                                           slot->name + " / " + juce::String(key.insert + 1)});
            }
            automation.primary().addItem(findLane, "Find automation lane...", !session.hasRecording() && !laneChoices.empty());
            if (!master)
            {
                automation.visibility().addItem(trackAutoShow, "Show lanes on this track", enabledCommand(trackAutoShow));
                automation.visibility().addItem(trackAutoHide, "Hide lanes on this track", enabledCommand(trackAutoHide));
            }
        }
        tools.addSubMenu("Automation", automation.build());
    };
    if (trackHit)
    {
        const auto selectedTogether = timeline.hasMultipleTracksSelected() && timeline.isTrackSelected(index);
        if (!selectedTogether)
        {
            juce::Component::SafePointer<juce::Component> focus = juce::Component::getCurrentlyFocusedComponent();
            const bool restoreMixerFocus = fromMixer && focus != nullptr &&
                                           (focus == &mixerView || mixerView.isParentOf(focus));
            selectTrack(index);
            if (restoreMixerFocus && focus != nullptr) focus->grabKeyboardFocus();
        }
        const auto& track = tracks[static_cast<size_t>(index)];
        target = track.id;
        // Query the clicked member while preserving the selected IDs and anchor.
        // Restore the original focus before displaying the asynchronous menu.
        const juce::ScopedValueSetter<int> clickedRow(timeline.selectedTrack, index);
        if (track.isMidi)
        {
            primary.addItem(trackToggleRoll, pianoRollOwner == track.id ? "Close piano roll" : "Open piano roll",
                            enabledCommand(trackToggleRoll));
            primary.addItem(trackSelectInstrument, "Select instrument", enabledCommand(trackSelectInstrument));
            if (hasInstrumentEditor(track))
                primary.addItem(trackEditInstrument, "Edit instrument", enabledCommand(trackEditInstrument));
        }
        primary.addItem(trackAnalysisCommand, timeline.shownAnalysis().contains(track.id) ? "Hide analysis" : "Show analysis",
                        enabledCommand(trackAnalysisCommand));
        const auto hasTakes = enabledCommand(trackTakeLanes);
        if (!fromMixer && hasTakes)
            primary.addItem(trackTakeLanes, "Show take lanes", true, timeline.showsTakes(index));

        addTrackClipboard(groups.clipboard());

        DawMenu controls{keys};
        const auto toggle = [&](int id, const char* label) {
            controls.addItem(id, label, enabledCommand(id), checkedCommand(id));
        };
        toggle(trackMute, "Mute");
        toggle(trackSolo, "Solo");
        if (!track.isGroup) toggle(trackArm, "Record arm");
        if (track.acceptsAudio()) toggle(trackMonitor, "Input monitoring");
        if (track.isMidi) toggle(trackFollowTranspose, "Follow section transposition");
        controls.addSeparator();
        toggle(trackVcaGroups, "VCA groups...");
        controls.addItem(viewSignalPath, "Signal path", enabledCommand(viewSignalPath));
        if (track.acceptsAudio()) controls.addItem(trackLinkedEditing, "Linked editing...", enabledCommand(trackLinkedEditing));
        tools.addSubMenu("Track controls", std::move(controls));
        if (!fromMixer)
            addPluginLanes(tools, pluginParameters, track, index, timeline, keys, !session.hasRecording());
        addAutomation(index, !fromMixer);

        if (!track.isGroup)
        {
            DawMenu takes{keys};
            const auto versions = project.trackAlternatives.find(track.id);
            const auto recorded = versions != project.trackAlternatives.end() && versions->second.recordingTakeCount() > 0;
            takes.addItem(trackAlternativesCommand, recorded ? "Recorded takes..." : "Track alternatives...",
                          enabledCommand(trackAlternativesCommand));
            if (enabledCommand(trackLinkedComps)) takes.addItem(trackLinkedComps, "Linked comp versions...");
            if (!fromMixer && hasManagedTakes(project, index))
                takes.addItem(trackTakePicker, "Manage takes...", enabledCommand(trackTakePicker));
            if (hasTakes)
            {
                takes.addSeparator();
                takes.addItem(trackCopyComp, "Copy comp to new track", enabledCommand(trackCopyComp));
                takes.addItem(trackCopyCompRange, "Copy comp in ruler range to new track", enabledCommand(trackCopyCompRange));
                takes.addItem(trackFlattenComp, "Flatten comp...", enabledCommand(trackFlattenComp));
            }
            if (takes.getNumItems() > 1)
                tools.addSubMenu("Takes and comps", std::move(takes));
            else
                tools.addItem(trackAlternativesCommand, recorded ? "Recorded takes..." : "Track alternatives...",
                              enabledCommand(trackAlternativesCommand));
        }
        if (track.acceptsAudio())
        {
            DawMenu audio{keys};
            audio.addItem(trackAppendAudio, "Append audio...", enabledCommand(trackAppendAudio));
            audio.addItem(trackDetectChords, "Detect chords from audio...", enabledCommand(trackDetectChords));
            audio.addItem(editTrackToMidi, "Track to MIDI...", enabledCommand(editTrackToMidi));
            audio.addItem(trackGuitarTabs, "Guitar tabs", enabledCommand(trackGuitarTabs), checkedCommand(trackGuitarTabs));
            audio.addItem(trackMusicScore, "Music score", enabledCommand(trackMusicScore), checkedCommand(trackMusicScore));
            audio.addItem(trackFreeze, track.frozen ? "Unfreeze track" : "Freeze track", enabledCommand(trackFreeze));
            DawMenu split{keys};
            split.addItem(trackSplitStereoKeep, "Keep original muted", enabledCommand(trackSplitStereoKeep));
            split.addItem(trackSplitStereoReplace, "Replace original", enabledCommand(trackSplitStereoReplace));
            audio.addSubMenu("Split stereo to mono", std::move(split),
                             enabledCommand(trackSplitStereoKeep) || enabledCommand(trackSplitStereoReplace));
            if (track.autoScore)
            {
                audio.addSeparator();
                audio.addItem(trackShowAutoScore, track.autoScoreVisible ? "Hide auto score" : "Show auto score",
                              enabledCommand(trackShowAutoScore));
                audio.addItem(trackAutoScore, "Regenerate auto score", enabledCommand(trackAutoScore));
                audio.addSeparator();
                audio.addItem(trackRemoveAutoScore, "Remove auto score", enabledCommand(trackRemoveAutoScore));
            }
            else
                audio.addItem(trackAutoScore, "Add auto score", enabledCommand(trackAutoScore));
            tools.addSubMenu("Audio edits", std::move(audio));
        }
        if (track.isMidi)
        {
            DawMenu midiTools{keys};
            if (track.drumKit) midiTools.addItem(trackOpenDrumEditor, "Open drum editor", enabledCommand(trackOpenDrumEditor));
            midiTools.addItem(trackGenerateDrummer, "Auto drummer...", enabledCommand(trackGenerateDrummer));
            midiTools.addItem(trackGenerateBass, "Auto bass...", enabledCommand(trackGenerateBass));
            midiTools.addItem(trackGeneratePiano, "Auto piano...", enabledCommand(trackGeneratePiano));
            midiTools.addItem(trackMidiRandomizer, "MIDI randomizer...", enabledCommand(trackMidiRandomizer));
            midiTools.addItem(trackCleanMidi, "Clean up MIDI...", enabledCommand(trackCleanMidi));
            if (!track.drumKit || checkedCommand(trackGuitarTabs))
                midiTools.addItem(trackGuitarTabs, "Guitar tabs", enabledCommand(trackGuitarTabs), checkedCommand(trackGuitarTabs));
            if (!track.drumKit || checkedCommand(trackMusicScore))
                midiTools.addItem(trackMusicScore, "Music score", enabledCommand(trackMusicScore), checkedCommand(trackMusicScore));
            midiTools.addItem(trackInstrumentAutomation, "Automate instrument parameters...", enabledCommand(trackInstrumentAutomation));
            tools.addSubMenu("MIDI tools", std::move(midiTools));
            DawMenu bounce{keys};
            bounce.addItem(trackBounce, "Mute source track", enabledCommand(trackBounce));
            bounce.addItem(trackBounceKeep, "Keep source audible", enabledCommand(trackBounceKeep));
            tools.addSubMenu("Bounce to audio", bounce, enabledCommand(trackBounce));
        }
        DawMenu sounds{keys};
        sounds.addItem(trackPatchMacros, "Patch macros...", enabledCommand(trackPatchMacros));
        if (track.isMidi)
        {
            sounds.addItem(trackSampler, "Sampler...", enabledCommand(trackSampler));
            sounds.addItem(trackDrumPads, "Drum pads...", enabledCommand(trackDrumPads));
        }
        if (track.guitarRig)
            sounds.addItem(trackGuitarRig, "Legacy guitar rig...", enabledCommand(trackGuitarRig));
        if (!track.isGroup)
        {
            DawMenu patches{keys};
            const auto available = canUseTrackPatches(track);
            patches.addItem(trackPatches, "Track patches...", available);
            patches.addItem(trackSavePatch, "Save patch...", available);
            patches.addSeparator();
            patches.addItem(trackCopyPatch, "Copy track patch", available);
            patches.addItem(trackPastePatch, "Paste track patch", available && trackPatchClipboard.has_value());
            tools.addSubMenu("Patches", patches);
            if (sounds.getNumItems() > 1)
                tools.addSubMenu("Sound tools", std::move(sounds));
            else
                tools.addItem(trackPatchMacros, "Patch macros...", enabledCommand(trackPatchMacros));
        }

        if (!track.isGroup)
        {
            DawMenu outputs{keys};
            routes.push_back(juce::Uuid::null());
            outputs.addItem(routeFirst, "Master", true, track.outputGroup.isNull());
            for (const auto& group : tracks)
                if (group.isGroup)
                {
                    outputs.addItem(routeFirst + static_cast<int>(routes.size()), group.name, true, group.id == track.outputGroup);
                    routes.push_back(group.id);
                }
            if (routes.size() > 1)
                properties.addSubMenu("Output to", std::move(outputs), !session.hasRecording());
            else
                properties.addItem(viewRoutingMatrix, "Routing matrix...", enabledCommand(viewRoutingMatrix));
        }
        DawMenu destinations{keys};
        destinations.addItem(trackMoveUp, fromMixer ? "Move track left" : "Move track up", enabledCommand(trackMoveUp));
        destinations.addItem(trackMoveDown, fromMixer ? "Move track right" : "Move track down", enabledCommand(trackMoveDown));
        destinations.addItem(trackMoveBlock, "Move tracks...", enabledCommand(trackMoveBlock));
        destinations.addSeparator();
        const auto* currentFolder = timeline.folderAt(index);
        destinations.addItem(moveToRoot, "Top level (no folder)", currentFolder != nullptr, currentFolder == nullptr);
        for (const auto& folder : timeline.folders())
        {
            const auto id = folderFirst + static_cast<int>(folderDestinations.size());
            const auto current = &folder == currentFolder;
            destinations.addItem(id, folder.name, !current, current);
            folderDestinations.push_back(folder.id);
        }
        destinations.addSeparator();
        destinations.addItem(moveToNewFolder, "New folder...", timeline.canCreateFolder());
        properties.addSubMenu("Move to", destinations, !session.hasRecording());
        if (!fromMixer)
        {
            DawMenu size{keys};
            size.addItem(trackSuperCompact, "Super compact", enabledCommand(trackSuperCompact), checkedCommand(trackSuperCompact));
            size.addItem(trackCompact, "Compact", enabledCommand(trackCompact), checkedCommand(trackCompact));
            size.addItem(trackNormal, "Standard", enabledCommand(trackNormal), checkedCommand(trackNormal));
            size.addItem(trackExpand, "Expanded", enabledCommand(trackExpand), checkedCommand(trackExpand));
            properties.addSubMenu("Track size", size);
        }
        addEditLockMenu(properties, trackUnlock, track.editLock);
        properties.addItem(trackSettings, "Track settings...", enabledCommand(trackSettings));
        properties.addItem(trackRename, selectedTogether ? "Rename selected tracks..." : "Rename track", enabledCommand(trackRename));
        properties.addItem(trackColourCommand, "Track color...", enabledCommand(trackColourCommand));
        if (track.isMidi)
        {
            DawMenu exports{keys};
            exports.addItem(trackExportWav, "WAV...", enabledCommand(trackExportWav));
            exports.addItem(trackExportMidi, "MIDI...", enabledCommand(trackExportMidi));
            properties.addSubMenu("Export track", std::move(exports));
        }
        else
            properties.addItem(trackExportWav, "Export WAV...", enabledCommand(trackExportWav));

        if (!fromMixer)
            visibility.addItem(trackPin, checkedCommand(trackPin) ? (selectedTogether ? "Unpin tracks" : "Unpin track")
                                                                   : (selectedTogether ? "Pin tracks" : "Pin track"),
                               enabledCommand(trackPin));
        visibility.addItem(trackHide, selectedTogether ? "Hide selected tracks" : "Hide track", enabledCommand(trackHide));
        groups.destructive().addItem(trackRemove, selectedTogether ? "Delete selected tracks" : "Delete track",
                                     enabledCommand(trackRemove));
    }
    else if (masterHit)
    {
        selectMixerChannel(-1);
        primary.addItem(trackSettings, "Master settings...", enabledCommand(trackSettings));
        primary.addItem(trackAnalysisCommand, showMasterAnalysis ? "Hide analysis" : "Show analysis", enabledCommand(trackAnalysisCommand));
        tools.addItem(trackMute, "Mute", enabledCommand(trackMute), checkedCommand(trackMute));
        addAutomation(Session::masterAutomationRow, true);
        tools.addItem(viewSignalPath, "Signal path", enabledCommand(viewSignalPath));
        properties.addItem(trackColourCommand, "Track color...", enabledCommand(trackColourCommand));
        if (!fromMixer)
        {
            properties.addItem(trackMoveUp, "Move track up", enabledCommand(trackMoveUp));
            properties.addItem(trackMoveDown, "Move track down", enabledCommand(trackMoveDown));
        }
    }
    else
    {
        addProjectTrackActions(primary, true, fromMixer);
        if (!fromMixer)
        {
            DawMenu editing{keys};
            editing.addItem(trackSelectAll, "Select all visible tracks", enabledCommand(trackSelectAll));
            editing.addItem(trackSelectInstruments, "Select all visible instrument tracks", enabledCommand(trackSelectInstruments));
            editing.addSeparator();
            addTrackClipboard(editing);
            editing.addSeparator();
            editing.addItem(trackMoveBlock, "Move tracks...", enabledCommand(trackMoveBlock));
            tools.addSubMenu("Edit tracks", std::move(editing));
        }
        addGlobalTrackActions(properties);
    }
    if (fromMixer && (trackHit || masterHit))
    {
        const auto compact = mixerView.isStripCompact(index);
        DawMenu strip{keys};
        strip.addItem(compactStrip, "Compact", true, compact);
        strip.addItem(normalStrip, "Standard", true, !compact);
        properties.addSubMenu("Mixer strip size", std::move(strip));
    }
    else if (fromMixer)
    {
        tools.addItem(configureReference, "Set up Reference A/B", !session.hasRecording());
        DawMenu strips{keys};
        strips.addItem(compactMix, "Compact", true, mixerView.allStripsCompact(true));
        strips.addItem(normalMix, "Standard", true, mixerView.allStripsCompact(false));
        properties.addSubMenu("All mixer strips", strips);
        properties.addItem(viewCueMixes, "Monitor and cue mixes...", enabledCommand(viewCueMixes));
        properties.addItem(viewOutputControl, "Output control...", enabledCommand(viewOutputControl));
        properties.addItem(viewArrangementNavigator, "Track navigator and song minimap", true, arrangementNavigator.isVisible());
        properties.addItem(viewAnalyzerOverview, "Song overview", true, songOverview.isVisible());
        visibility.addItem(hideMix, "Hide mixer");
    }

    groups.build().showMenuAsync({}, [safe = juce::Component::SafePointer<Editor>(this), target, masterHit,
                                      routes = std::move(routes), folderDestinations = std::move(folderDestinations),
                                      pluginParameters = std::move(pluginParameters), selection = timeline.trackSelection(),
                                      laneChoices = std::move(laneChoices), revision = project.revision](int result) mutable {
        auto* editor = safe.getComponent();
        if (!editor || result == 0 || editor->projectOpenJob) return;
        if (editor->runGlobalTrackMenuCommand(result)) return;
        if (editor->session.revision() != revision || (masterHit && !editor->masterSelected)) return;
        if (editor->timeline.trackSelection() != selection) return;
        const auto row = target ? editor->trackIndex(*target) : -1;
        if (target && (row < 0 || !editor->timeline.isTrackSelected(row))) return;
        if (result == findLane && (masterHit || target))
        {
            if (editor->session.hasRecording() || laneChoices.empty()) return;
            if (target) editor->selectTrack(row);
            // Rank only current choices. History carries labels, never a dispatch ID from another track.
            const auto recent = juce::StringArray::fromLines(editor->getProperties()["recentLaneSearch"].toString());
            const auto rank = [&](const auto& item) {
                const auto position = recent.indexOf(item.name);
                return position < 0 ? recent.size() : position;
            };
            std::stable_sort(laneChoices.begin(), laneChoices.end(), [&](const auto& a, const auto& b) {
                return rank(a) < rank(b);
            });
            auto choose = [safe, target, masterHit, revision, recent, choices = laneChoices,
                           parameters = std::move(pluginParameters)](int id) {
                auto* owner = safe.getComponent();
                if (!owner || owner->projectOpenJob || owner->session.hasRecording() ||
                    owner->session.revision() != revision || owner->masterSelected != masterHit ||
                    (target && owner->trackIndex(*target) != owner->timeline.selectedTrack)) return;
                const auto item = std::find_if(choices.begin(), choices.end(), [id](const auto& entry) { return entry.id == id; });
                if (item == choices.end()) return;
                auto history = recent;
                history.removeString(item->name);
                history.insert(0, item->name);
                while (history.size() > 6) history.remove(history.size() - 1);
                owner->getProperties().set("recentLaneSearch", history.joinIntoString("\n"));
                if (isAutomationLaneCommand(id))
                {
                    if (owner->enabledCommand(id)) owner->runCommand(id);
                }
                else if (juce::isPositiveAndBelow(id - pluginParameterFirst, static_cast<int>(parameters.size())))
                {
                    const auto& [key, lane] = parameters[static_cast<size_t>(id - pluginParameterFirst)];
                    owner->showPluginLane(key, lane, revision);
                }
            };
            auto form = std::make_unique<CommandPalette>(laneChoices, std::move(choose));
            auto* picker = form.get();
            launchSettingsDialog(std::move(form), *editor, tr("Find automation lane"));
            picker->focusSearch();
            return;
        }
        if (result == configureReference)
        {
            if (!editor->session.hasRecording()) editor->selectMixerReference();
            return;
        }
        if (result == trackAnalysisCommand)
        {
            if (editor->enabledCommand(result)) editor->toggleAnalysis(target.value_or(juce::Uuid::null()));
            return;
        }
        if (result == pasteTrackAtEndItem)
        {
            if (editor->enabledCommand(trackPasteAfter))
                editor->pasteTrackSelection(TrackPastePosition::end);
            return;
        }

        if (target && (result == touchPluginParameter || result >= pluginParameterFirst) && editor->session.hasRecording()) return;
        if (target && result == touchPluginParameter)
            return editor->armPluginLaneTouch(*target);
        if (target && juce::isPositiveAndBelow(result - pluginParameterFirst, static_cast<int>(pluginParameters.size())))
        {
            const auto& [key, lane] = pluginParameters[static_cast<size_t>(result - pluginParameterFirst)];
            editor->showPluginLane(key, lane, revision);
            return;
        }
        if (result == hideMix)
        {
            if (editor->mixerOpen) editor->showMixer();
            return;
        }
        if (result == compactMix || result == normalMix)
        {
            editor->mixerView.setAllStripWidths(result == compactMix);
            return;
        }
        if (result == viewSignalPath)
        {
            if (editor->enabledCommand(result))
                editor->showSignalPath(masterHit ? std::optional{editor->session.arrangement().master.id} : target);
            return;
        }
        if (result == compactStrip || result == normalStrip)
        {
            editor->mixerView.setStripWidth(row, result == compactStrip);
            return;
        }
        if (target && result >= routeFirst && editor->session.hasRecording()) return;
        if (target && result == moveToRoot)
        {
            editor->moveTrackToFolder(*target, std::nullopt);
            return;
        }
        if (target && result == moveToNewFolder)
        {
            editor->createTrackFolder(target);
            return;
        }
        if (target && juce::isPositiveAndBelow(result - folderFirst, static_cast<int>(folderDestinations.size())))
        {
            editor->moveTrackToFolder(*target, folderDestinations[static_cast<size_t>(result - folderFirst)]);
            return;
        }
        if (target && juce::isPositiveAndBelow(result - routeFirst, static_cast<int>(routes.size())))
        {
            if (editor->session.setTrackOutput(*target, routes[static_cast<size_t>(result - routeFirst)]))
                editor->midiEdited();
            return;
        }
        if (target && !usesTrackSelection(result)) editor->selectTrack(row);
        if (editor->enabledCommand(result)) editor->runCommand(result);
    });
}
}
