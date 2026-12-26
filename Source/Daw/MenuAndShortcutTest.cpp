#include "DawMenuLayout.h"
#include "ContextMenu.h"
#include "DawShortcuts.h"
#include "Timeline/Timeline.h"
#include "../Shared/Ui/UiLanguage.h"
#include <algorithm>
#include <cstdio>
#include <set>
#include <vector>

namespace studio
{
namespace
{
bool testFailure(const char* detail)
{
    std::fprintf(stderr, "%s\n", detail);
    return false;
}

bool testSelectAllClips()
{
    auto session = std::make_unique<Session>();
    if (session->addTrack() != 0 || session->addTrack({}, true) != 1)
        return testFailure("Could not set up Select all tracks.");
    app::Timeline timeline(*session);
    timeline.syncRows(session->arrangement());
    const std::vector tracks {timeline.trackId(0), timeline.trackId(1)};
    timeline.selectTracks(tracks);
    if (timeline.canSelectAllClips()) return testFailure("Select all was enabled without clips.");
    timeline.selectAllClips();
    if (timeline.trackSelection() != tracks || !timeline.hasMultipleTracksSelected())
        return testFailure("Empty Select all changed the target of Delete.");

    auto pattern = std::make_shared<MidiPattern>();
    pattern->notes = {{0.0, 0.5, 60, 100, 1}};
    pattern->beats = 2;
    const MidiClip midi {juce::Uuid{}, tracks.back(), "Test", 1, 2, pattern};
    if (!session->putMidiClip(midi)) return testFailure("Could not add the MIDI clip.");
    timeline.syncRows(session->arrangement());
    timeline.hideTracks({tracks.back()});
    if (timeline.canSelectAllClips()) return testFailure("Select all included a hidden track.");
    timeline.showAllTracks();
    if (!timeline.canSelectAllClips()) return testFailure("Select all missed the visible MIDI clip.");
    timeline.selectAllClips();
    if (!timeline.isMidiClipSelected(midi.id) || timeline.selectedMidi != midi.id)
        return testFailure("The selected MIDI clip lost focus.");

    std::vector<juce::Uuid> ids(4096);
    std::vector<MidiClip> clips;
    clips.reserve(ids.size());
    for (const auto& id : ids)
        clips.push_back({id, tracks.back(), "Test", static_cast<double>(clips.size()), 1, pattern});
    if (!session->editMidiClips(std::move(clips), {midi.id}))
        return testFailure("Could not create the 4096-clip project.");
    timeline.syncRows(session->arrangement());
    const auto start = juce::Time::getMillisecondCounterHiRes();
    timeline.selectAllClips();
    if (timeline.midiSelection() != ids || timeline.isMidiClipSelected(midi.id) ||
        !std::all_of(ids.begin(), ids.end(), [&](const auto& id) { return timeline.isMidiClipSelected(id); }))
        return testFailure("Large MIDI selection lost membership or order.");
    std::fprintf(stderr, "Select all and verify 4096 MIDI clips: %.2f ms\n", juce::Time::getMillisecondCounterHiRes() - start);
    timeline.selectTracks(tracks);
    if (timeline.isMidiClipSelected(ids.back()) || !timeline.midiSelection().empty() || timeline.selectedMidi)
        return testFailure("Selecting tracks left stale MIDI IDs.");
    return true;
}

juce::juce_wchar accessKey(const juce::String& label)
{
    for (int i = 0; i + 1 < label.length(); ++i)
        if (label[i] == '&')
        {
            if (label[i + 1] != '&')
                return juce::CharacterFunctions::toLowerCase(label[i + 1]);
            ++i;
        }
    return 0;
}
}

bool testDawMenuLayout()
{
    struct Menu
    {
        juce::String caption;
        size_t parent;
        std::vector<int> items;
        std::vector<juce::String> labels;
    };
    std::vector<Menu> menus(1);
    std::map<int, size_t> parents;
    auto valid = true;
    const auto append = [&](size_t menu, DawMenuEntries items) {
        for (const auto& [id, name] : items)
        {
            menus[menu].items.push_back(id);
            if (id != 0 && name)
                menus[menu].labels.push_back(name);
            if (id == trackGuitarTabs && name)
                valid &= juce::String(name).removeCharacters("&") == "Guitar tabs";
            if (id == trackMusicScore && name)
                valid &= juce::String(name).removeCharacters("&") == "Music score";
            if (id != 0)
                valid &= id >= fileOpen && id < menuCommandEnd && name && *name && parents.emplace(id, menu).second;
        }
    };
    const auto add = [&](const wchar_t* caption, DawMenuEntries items, size_t parent = 0) {
        const auto menu = menus.size();
        menus[parent].labels.push_back(caption);
        menus.push_back({juce::String(caption).removeCharacters("&"), parent, {}, {}});
        append(menu, items);
        return menu;
    };
    buildDawMenu(add, append, [&](size_t file) {
        add(L"Open &recent", {{fileProjectBrowser, L"Project browser..."}, {fileRecover, L"Recover autosave..."}}, file);
    });
    if (!valid || parents.contains(helpShortcuts))
        return testFailure("Menu IDs must be unique and Help must reuse the Settings shortcut action.");
    for (const auto& menu : menus)
    {
        // Windows cycles through items that share an access key instead of activating one.
        std::set<juce::juce_wchar> accessKeys;
        for (const auto& label : menu.labels)
            if (const auto key = accessKey(label); key != 0 && !accessKeys.insert(key).second)
                return testFailure(("Two entries in the same menu share an access key: " + label).toRawUTF8());
    }
    for (const auto& language : availableUiLanguages())
    {
        setUiLanguage(language.code);
        if (std::find(legacyLanguageCodes.begin() + 1, legacyLanguageCodes.end(), language.code) != legacyLanguageCodes.end())
            for (const auto* label : {"Guitar tabs", "Music score"})
                if (menuCaption(label) == label)
                    return testFailure((language.code + " missing " + label + " menu translation.").toRawUTF8());
        for (const auto& menu : menus)
        {
            juce::String used;
            std::set<juce::juce_wchar> assigned;
            for (const auto& label : menu.labels)
            {
                const auto translated = nativeMenuText(label, &used);
                const auto key = accessKey(translated);
                if (key && !assigned.insert(key).second)
                    return testFailure((language.code + " duplicate access key in " + menu.caption + ": " + translated).toRawUTF8());
                if (accessKey(label) && !key && (menu.caption == "Help" || menu.caption == "Convert"))
                    return testFailure((language.code + " missing access key in " + menu.caption + ": " + translated).toRawUTF8());
            }
        }
    }
    setUiLanguage("en");
    juce::StringArray topLevel;
    for (size_t i = 1; i < menus.size(); ++i)
        if (menus[i].parent == 0) topLevel.add(menus[i].caption);
    if (topLevel != juce::StringArray{"File", "Edit", "Track", "Transport", "Tools", "View", "Help"})
        return testFailure("Unexpected top-level menu order.");

    const auto inMenu = [&](int id, const char* menu, const char* parent) {
        const auto entry = parents.find(id);
        if (entry == parents.end()) return false;
        const auto& folder = menus[entry->second];
        return folder.caption == menu && menus[folder.parent].caption == parent;
    };
    if (!inMenu(appSettings, "Edit", "") || !inMenu(fileSaveAs, "File", "") || !inMenu(fileStartHub, "File", "") ||
        !inMenu(fileImportAaf, "Import", "File") || !inMenu(fileExportAaf, "Export", "File") ||
        !inMenu(fileRecover, "Open recent", "File") || !inMenu(editSplit, "Edit", "") ||
        !inMenu(transportRecord, "Transport", "") || !inMenu(viewAssistant, "Tools", "") ||
        !inMenu(viewRefineMix, "Tools", "") || !inMenu(viewReferenceComparison, "Tools", "") ||
        !inMenu(viewGuitarHarmony, "Tools", "") || !inMenu(viewSongSections, "Tools", "") ||
        !inMenu(viewTuner, "Performance tools", "Tools") ||
        !inMenu(viewVirtualKeyboard, "View", "") || !inMenu(viewCommandPalette, "View", "") || !inMenu(viewAnalyzerOverview, "Timeline", "View") ||
        !inMenu(viewBarTimes, "Timeline", "View") || !inMenu(viewGridOverTracks, "Timeline", "View") ||
        !inMenu(viewChordTrack, "Timeline", "View") || !inMenu(viewOverrideTrack, "Timeline", "View") ||
        !inMenu(viewTimeBar, "View", "") || !inMenu(editMidiEventList, "Edit", "") || !inMenu(editSelectAll, "Edit", "") ||
#if JUCE_WINDOWS
        !inMenu(helpSoftwareUpdates, "Help", "") ||
#endif
        !inMenu(helpUserGuide, "Help", "") || !inMenu(appShortcuts, "Help", "") || !inMenu(helpReleaseNotes, "Help", "") || !inMenu(helpAbout, "Help", "") ||
        !inMenu(rulerMarker, "Markers and range", "Edit") || !inMenu(rulerClearRange, "Markers and range", "Edit") ||
        !inMenu(editBounceProcessedRange, "Export", "File") || !inMenu(fileRenderQueue, "Export", "File") ||
        !inMenu(editAudioToMidi, "Convert", "Audio edits") || !inMenu(editTrackToMidi, "Convert", "Audio edits") ||
        !inMenu(trackGuitarTabs, "Convert", "Audio edits") || !inMenu(trackMusicScore, "Convert", "Audio edits") ||
        !inMenu(editSendToSampler, "Convert", "Audio edits") ||
        !inMenu(trackDetectChords, "Convert", "Audio edits") || !inMenu(viewProjectHistory, "View", "") || !inMenu(editTrimSelect, "Tools", "Edit") ||
        !inMenu(editRangeTool, "Tools", "Edit") || !inMenu(editTrimGain, "Tools", "Edit") || !inMenu(editTrimCrossfade, "Tools", "Edit") ||
        !inMenu(editNormalizeClipPeak, "Audio edits", "Edit") || !inMenu(editHealSplit, "Audio edits", "Edit"))
        return testFailure("A common menu command moved to an unexpected group.");

    if (!inMenu(trackAnalysisCommand, "Track views", "View") || !inMenu(viewEffectsRack, "Track views", "View") ||
        !inMenu(viewDeviceDock, "Track views", "View") ||
        !inMenu(viewLevelMeters, "View", "") || !inMenu(viewMixer, "View", "") || !inMenu(viewMixingConsole, "View", ""))
        return testFailure("Track views must be separate from global Mixer and metering commands.");

    for (int id = fileOpen; id < menuCommandEnd; ++id)
    {
        if (id == retiredPracticeCommand)
        {
            if (parents.contains(id)) return testFailure("Retired command exposed in a menu.");
            continue;
        }
        // These implementation IDs are reached through selection-aware Edit commands.
        if (id == helpShortcuts || id == editCutClips || id == editCopyClip ||
            id == editPaste || id == editDuplicate || id == editDelete) continue;
       #if !JUCE_WINDOWS
        if (id == helpSoftwareUpdates) continue;
       #endif
        if (!parents.contains(id))
            return testFailure(("No menu or documented redirect for ID " + juce::String(id)).toRawUTF8());
    }
    if (!inMenu(trackMute, "Track controls", "Track") || !inMenu(trackToggleRoll, "MIDI tools", "Track") ||
        !inMenu(viewExpandAutomation, "All automation lanes", "View") || !inMenu(focusNextTrack, "Select", "Track"))
        return testFailure("Track actions and project-wide lane actions must stay in their own groups.");

    ContextMenu groups;
    groups.destructive().addItem(trackRemove, "Delete track", false);
    groups.primary().addItem(trackToggleRoll, "Open piano roll", true, true);
    groups.primary().addSeparator();
    groups.tools().addSeparator();
    groups.visibility().addItem(trackHide, "Hide track");
    const auto built = groups.build();
    std::vector<int> order;
    juce::PopupMenu::MenuItemIterator it(built);
    while (it.next())
    {
        const auto& item = it.getItem();
        if ((item.itemID == trackToggleRoll && !item.isTicked) || (item.itemID == trackRemove && item.isEnabled))
            return testFailure("Menu composition lost an action state.");
        order.push_back(item.isSeparator ? 0 : item.itemID);
    }
    if (order != std::vector<int>{trackToggleRoll, 0, trackHide, 0, trackRemove})
        return testFailure("A late extension changed the final destructive section or left empty groups.");

    const auto routing = parents.find(viewSignalPath);
    if (routing == parents.end() || !inMenu(viewSignalPath, "Routing and monitoring", "View") ||
        menus[routing->second].items != std::vector<int>{viewSignalPath, viewRoutingMatrix, viewCueMixes, viewOutputControl, viewHardwareInsert})
        return testFailure("Routing and monitoring commands are missing or out of order.");

    for (int id = automationLaneCommandBase; id < viewCommandPalette; ++id)
    {
        const auto entry = parents.find(id);
        if (entry == parents.end())
            return testFailure("An automation lane command is missing from the menu.");
        const auto [action, parameter] = decodeAutomationLaneCommand(id);
        const auto& group = menus[entry->second];
        if (group.caption != juce::String(automationLaneActions[static_cast<size_t>(action)]) ||
            menus[group.parent].caption != "Automation" || automationLaneCommand(action, parameter) != id)
            return testFailure("An automation lane command belongs to the wrong submenu.");
    }
    return testSelectAllClips();
}

bool testDawShortcuts()
{
    using namespace shortcuts;
    std::set<int> ids;
    std::set<juce::String> storageKeys;
    for (const auto& action : actions)
        if (!ids.insert(action.id).second || !storageKeys.emplace(action.storageKey).second ||
            juce::String(action.label).isEmpty() || juce::String(action.category).isEmpty())
            return testFailure("Shortcut actions need unique command and storage IDs and nonempty labels.");

    for (size_t preset = 0; preset < presetNames.size(); ++preset)
    {
        const Profile profile{static_cast<Preset>(preset)};
        for (const auto& action : actions)
        {
            for (const auto key : profile.keys(action))
                if (key && (!valid(key) || profile.match(key) != &action || profile.match(key, action.id)))
                    return testFailure("A shortcut preset contains an invalid or duplicate binding.");
        }
        if (decode(encode(profile)) != profile)
            return testFailure("A shortcut preset did not survive a save/load round trip.");
    }

    if (fromPress(juce::KeyPress('s', juce::ModifierKeys(ctrl), 0)) != Key{'S', ctrl} ||
        fromPress(juce::KeyPress('=', juce::ModifierKeys(ctrl | shift), '+')) != Key{'+', ctrl} ||
        valid({juce::KeyPress::escapeKey}) || valid({juce::KeyPress::F10Key}) || valid({'2', ctrl | alt}) ||
        valid({'F', alt}) || valid({juce::KeyPress::F4Key, alt}) || valid({0, ctrl}))
        return testFailure("A shortcut is normalized incorrectly or overrides a reserved key.");

    Profile help;
    const Key helpKey{juce::KeyPress::F7Key};
    help.overrides[appShortcuts] = helpKey;
    if (menuHint(decode(encode(help)), appShortcuts) != helpKey.description())
        return testFailure("Help lost a custom Keyboard shortcuts binding.");

    Profile reassigned;
    reassigned.overrides = {{fileSave, {}}, {viewFollow, {'S', ctrl}}, {viewMixer, {'P', ctrl | shift}}};
    const auto restored = decode(encode(reassigned));
    if (restored != reassigned || restored.match({'S', ctrl}) != find(viewFollow) ||
        restored.match({'P', ctrl | shift}) != find(viewMixer) || restored.keys(*find(viewCommandPalette))[0])
        return testFailure("A reassigned or explicitly cleared shortcut did not survive a round trip.");

    Profile invalid;
    invalid.overrides = {{fileSave, {'O', ctrl}}, {editUndo, {'S', ctrl}}, {viewFollow, {'Z', ctrl}},
                         {transportRecord, {juce::KeyPress::F7Key}}, {viewTuner, {juce::KeyPress::F7Key}},
                         {viewMixer, {juce::KeyPress::F6Key}}};
    Profile recovered;
    recovered.overrides = {{transportRecord, {juce::KeyPress::F7Key}}, {viewMixer, {juce::KeyPress::F6Key}}};
    if (decode(encode(invalid)) != recovered)
        return testFailure("Shortcut conflict recovery discarded a valid override or left a conflict behind.");

    if (menuHint({}, trackCopy) != menuHint({}, editCopySelection) || menuHint({}, trackCopy).isEmpty() ||
        menuHint({}, trackPasteBefore) == menuHint({}, trackPasteAfter) ||
        menuHint({}, trackPasteBefore).isEmpty() || menuHint({}, trackPasteAfter).isEmpty())
        return testFailure("Context menu shortcut hints do not match their effective actions.");
    return true;
}
}
