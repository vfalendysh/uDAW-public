#pragma once

#include "DawCommands.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <optional>

namespace studio::shortcuts
{
inline constexpr int ctrl = juce::ModifierKeys::ctrlModifier;
inline constexpr int shift = juce::ModifierKeys::shiftModifier;
inline constexpr int alt = juce::ModifierKeys::altModifier;
inline constexpr int command = juce::ModifierKeys::commandModifier;
inline constexpr int modifierMask = ctrl | shift | alt | command;

struct Key
{
    int code = 0, modifiers = 0;
    bool operator==(const Key&) const = default;
    explicit operator bool() const { return code != 0; }
    juce::String description() const
    {
        if (code == 0) return {};
        return juce::KeyPress(code, juce::ModifierKeys(modifiers), 0).getTextDescription()
            .replace("ctrl + ", "Ctrl+").replace("shift + ", "Shift+").replace("alt + ", "Alt+")
            .replace("command + ", "Command+").replace("cursor left", "Left").replace("cursor right", "Right")
            .replace("cursor up", "Up").replace("cursor down", "Down")
            .replace("spacebar", "Space").replace("delete", "Delete").replace("return", "Enter");
    }
};

inline Key fromPress(const juce::KeyPress& press)
{
    auto code = press.getKeyCode();
    auto modifiers = press.getModifiers().getRawFlags() & modifierMask;
    if (code >= 'a' && code <= 'z') code += 'A' - 'a';
    if ((modifiers & ctrl) != 0 && (code == '=' || code == '+' || press.getTextCharacter() == '+'))
    {
        code = '+';
        modifiers &= ~shift;
    }
    return {code, modifiers};
}

inline bool reserved(Key key)
{
    return key.code == juce::KeyPress::escapeKey ||
           (key.code == juce::KeyPress::F10Key && key.modifiers == 0) ||
           (key.code == juce::KeyPress::F4Key && (key.modifiers & alt) != 0) ||
           (key.modifiers == (ctrl | alt) && key.code >= '1' && key.code <= '8') ||
           (key.modifiers == alt && key.code >= 'A' && key.code <= 'Z');
}

inline bool valid(Key key)
{
    if (!key) return key.modifiers == 0;
    return key.code > 0 && key.modifiers == (key.modifiers & modifierMask) &&
        !reserved(key) && key.description().isNotEmpty();
}

enum class Preset { defaults, editing, recording };
inline constexpr std::array presetNames {"uDAW Default", "Editing", "Recording"};

struct Action
{
    int id;
    const char* storageKey;
    const char* category;
    const char* label;
    Key primary = {}, alternate = {}, editing = {}, recording = {};
};

inline const std::array actions {
    Action{fileNewProject, "new", "File", "New project", {'N', ctrl}},
    Action{fileOpen, "open", "File", "Open project", {'O', ctrl}},
    Action{fileSave, "save", "File", "Save project", {'S', ctrl}},
    Action{fileSaveAs, "saveAs", "File", "Save project as", {'S', ctrl | shift}},
    Action{fileImport, "importAudio", "File", "Import audio"},
    Action{fileExport, "exportMix", "File", "Export mix"},
    Action{fileExportStems, "exportStems", "File", "Export stems"},
    Action{fileRenderQueue, "renderQueue", "File", "Render queue"},
    Action{editUndo, "undo", "Edit", "Undo", {'Z', ctrl}},
    Action{editRedo, "redo", "Edit", "Redo", {'Y', ctrl}, {'Z', ctrl | shift}},
    Action{editCutSelection, "cut", "Edit", "Cut selection", {'X', ctrl}},
    Action{editCopySelection, "copy", "Edit", "Copy selection", {'C', ctrl}},
    Action{editPasteSelection, "paste", "Edit", "Paste", {'V', ctrl}},
    Action{trackPasteBefore, "pasteBefore", "Edit", "Paste tracks before selection", {'V', ctrl | shift}},
    Action{editDuplicateSelection, "duplicate", "Edit", "Duplicate selection", {'D', ctrl}},
    Action{editDeleteSelection, "delete", "Edit", "Delete selection", {juce::KeyPress::deleteKey}},
    Action{editSelectTrackClips, "selectTrackClips", "Edit", "Select all clips on track", {'A', ctrl}},
    Action{editSplit, "split", "Edit", "Split at playhead", {'S'}},
    Action{editGroupClips, "group", "Edit", "Group clips", {'G', ctrl}},
    Action{editUngroupClips, "ungroup", "Edit", "Ungroup clips", {'U', ctrl | shift}},
    Action{editNudgeLeft, "nudgeLeft", "Edit", "Nudge left", {juce::KeyPress::leftKey, ctrl}},
    Action{editNudgeRight, "nudgeRight", "Edit", "Nudge right", {juce::KeyPress::rightKey, ctrl}},
    Action{rulerInsertGap, "insertGap", "Edit", "Insert gap", {'G', ctrl | shift}},
    Action{editTrimSelect, "selectTool", "Edit", "Select tool", {}, {}, {'V'}},
    Action{editRangeTool, "rangeTool", "Edit", "Range tool", {}, {}, {'R'}},
    Action{editTrimSlip, "slipTool", "Edit", "Slip tool", {}, {}, {'I'}},
    Action{editTrimRoll, "rollTool", "Edit", "Roll trim tool", {}, {}, {'T'}},
    Action{editTrimGain, "gainTool", "Edit", "Clip gain envelope tool", {}, {}, {'G'}},
    Action{editAutoCrossfade, "autoCrossfade", "Edit", "Automatic crossfade", {}, {}, {'X'}},
    Action{trackAdd, "addAudioTrack", "Track", "Add audio track"},
    Action{trackAddMidi, "addInstrumentTrack", "Track", "Add instrument track"},
    Action{trackRename, "renameTrack", "Track", "Rename track", {juce::KeyPress::F2Key}},
    Action{trackMoveUp, "moveTrackUp", "Track", "Move track up", {juce::KeyPress::upKey, ctrl}},
    Action{trackMoveDown, "moveTrackDown", "Track", "Move track down", {juce::KeyPress::downKey, ctrl}},
    Action{focusPreviousTrack, "previousTrack", "Track", "Select previous track", {juce::KeyPress::upKey, alt}},
    Action{focusNextTrack, "nextTrack", "Track", "Select next track", {juce::KeyPress::downKey, alt}},
    Action{transportPlay, "play", "Transport", "Play / pause", {juce::KeyPress::spaceKey}},
    Action{transportStop, "stop", "Transport", "Stop", {}, {}, {}, {juce::KeyPress::returnKey}},
    Action{transportBack, "back", "Transport", "Back one bar", {juce::KeyPress::leftKey}},
    Action{transportForward, "forward", "Transport", "Forward one bar", {juce::KeyPress::rightKey}},
    Action{transportLoop, "loop", "Transport", "Loop ruler range", {'L'}},
    Action{transportPunch, "punch", "Transport", "Punch in"},
    Action{transportRecord, "record", "Transport", "Record / end take", {}, {}, {}, {'R'}},
    Action{transportRecordReady, "recordReady", "Transport", "Record ready", {}, {}, {}, {'R', shift}},
    Action{transportRetryTake, "retryTake", "Transport", "Retry take", {'R', ctrl | shift}},
    Action{transportCaptureAudio, "captureAudio", "Transport", "Capture recent audio", {}, {}, {}, {'A', shift}},
    Action{transportCaptureMidi, "captureMidi", "Transport", "Capture recent MIDI", {}, {}, {}, {'M', shift}},
    Action{rulerMarker, "marker", "Transport", "Add marker at playhead", {}, {}, {'M'}, {'M'}},
    Action{viewZoomIn, "zoomIn", "View", "Zoom in", {'+', ctrl}},
    Action{viewZoomOut, "zoomOut", "View", "Zoom out", {'-', ctrl}},
    Action{viewFullScreen, "fullScreen", "View", "Full screen", {juce::KeyPress::F11Key}},
    Action{viewFollow, "follow", "View", "Follow playhead"},
    Action{viewMixer, "mixer", "View", "Mixer"},
    Action{viewMixingConsole, "mixingConsole", "View", "Mixing console"},
    Action{viewTuner, "tuner", "View", "Tuner", {}, {}, {}, {'T'}},
    Action{viewSceneLauncher, "scenes", "View", "Song section launcher"},
    Action{viewEditingViews, "editingViews", "View", "Saved editing views"},
    Action{appSettings, "settings", "Settings", "Settings"},
    Action{appShortcuts, "shortcuts", "Settings", "Keyboard shortcuts"},
    Action{viewVirtualKeyboard, "virtualKeyboard", "View", "Virtual keyboard", {'K', ctrl | shift}},
    Action{viewCommandPalette, "commandPalette", "View", "Command palette", {'P', ctrl | shift}}
};

inline const Action* find(int id)
{
    const auto action = std::find_if(actions.begin(), actions.end(), [id](const auto& item) { return item.id == id; });
    return action == actions.end() ? nullptr : &*action;
}

struct Profile
{
    Preset preset = Preset::defaults;
    std::map<int, Key> overrides;
    bool operator==(const Profile&) const = default;

    std::array<Key, 2> keys(const Action& action) const
    {
        if (const auto custom = overrides.find(action.id); custom != overrides.end()) return {custom->second, {}};
        // Keep a key that was already customized before the palette was added.
        if ((action.id == viewCommandPalette || action.id == viewVirtualKeyboard) && std::any_of(overrides.begin(), overrides.end(), [&](const auto& item) {
                return item.second == action.primary;
            }))
            return {};
        if (preset == Preset::editing && action.editing) return {action.editing, {}};
        if (preset == Preset::recording && action.recording) return {action.recording, {}};
        return {action.primary, action.alternate};
    }

    const Action* match(Key key, int except = 0) const
    {
        if (!key) return nullptr;
        for (const auto& action : actions)
            if (action.id != except)
            {
                const auto binding = keys(action);
                if (binding[0] == key || binding[1] == key) return &action;
            }
        return nullptr;
    }
};

inline juce::var encode(const Profile& profile)
{
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty("preset", static_cast<int>(profile.preset));
    juce::Array<juce::var> keys;
    for (const auto& [id, key] : profile.overrides)
        if (const auto* action = find(id))
            keys.add(juce::Array<juce::var>{action->storageKey, key.code, key.modifiers});
    root->setProperty("keys", juce::var(keys));
    return juce::var(root.release());
}

inline Profile decode(const juce::var& data)
{
    Profile result;
    const auto* root = data.getDynamicObject();
    if (!root) return result;
    const auto preset = root->getProperty("preset");
    if (preset.isInt() && juce::isPositiveAndBelow(static_cast<int>(preset), static_cast<int>(presetNames.size())))
        result.preset = static_cast<Preset>(static_cast<int>(preset));
    const auto* keys = root->getProperty("keys").getArray();
    if (!keys) return result;
    for (const auto& entry : *keys)
    {
        const auto* row = entry.getArray();
        if (!row || row->size() != 3 || !(*row)[0].isString() || !(*row)[1].isInt() || !(*row)[2].isInt()) continue;
        const auto storageKey = (*row)[0].toString();
        const auto found = std::find_if(actions.begin(), actions.end(), [&](const auto& action) {
            return storageKey == action.storageKey;
        });
        const Key key{static_cast<int>((*row)[1]), static_cast<int>((*row)[2])};
        if (found != actions.end() && valid(key)) result.overrides.emplace(found->id, key);
    }
    // A removed override restores the default binding, which may uncover another conflict.
    auto removed = false;
    do
    {
        removed = false;
        for (const auto& action : actions)
        {
            const auto custom = result.overrides.find(action.id);
            if (custom == result.overrides.end()) continue;
            const auto* other = result.match(custom->second, action.id);
            if (other && (!result.overrides.contains(other->id) || other < &action))
            {
                result.overrides.erase(custom);
                removed = true;
            }
        }
    }
    while (removed);
    return result;
}

inline int menuAction(int id)
{
    switch (id)
    {
        case editCopyClip: case trackCopy: return editCopySelection;
        case editCutClips: case editCutRange: case trackCut: return editCutSelection;
        case editPaste: case trackPasteAfter: return editPasteSelection;
        case editDuplicate: case trackDuplicate: return editDuplicateSelection;
        case editDelete: case trackRemove: return editDeleteSelection;
        default: return id;
    }
}

inline juce::String menuHint(const Profile& profile, int id)
{
    if (id == editClearTrackRange) return juce::KeyPress(juce::KeyPress::escapeKey).getTextDescription();
    if (const auto* action = find(menuAction(id))) return profile.keys(*action)[0].description();
    return {};
}
}
