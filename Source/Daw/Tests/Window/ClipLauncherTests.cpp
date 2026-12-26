#include "../../Editor/Editor.h"
#include "../../ClipLauncherView.h"
#include "DispatchWindowMessages.h"

#include "ShortDialogChecks.h"

namespace studio::app
{
bool Editor::testClipLauncherWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* check) {
        std::fprintf(stderr, "Clip launcher window: %s\n", check);
        return false;
    };
    const auto before = session.arrangement();
    if (before.clips.empty() || before.clipLauncher) return fail("the audio arrangement fixture is unavailable");
    const auto midiRow = session.addTrack({}, true);
    if (midiRow < 0) return fail("could not create the MIDI fixture track");
    auto pattern = std::make_shared<MidiPattern>();
    pattern->beats = 2;
    pattern->notes = {{0.25, 0.25, 57, 100, 1}, {1, 0.5, 64, 100, 1}};
    const auto midiId = session.arrangement().tracks[static_cast<size_t>(midiRow)].id;
    const MidiClip midi {juce::Uuid(), midiId, "Fifth motif", 0, 2, pattern};
    if (!session.putMidiClip(midi)) return fail("could not create the MIDI fixture clip");
    midiEdited();

    runCommand(viewClipLauncher);
    auto* view = clipLauncherWindow ? clipLauncherWindow->getContentComponent() : nullptr;
    if (!view || !view->isShowing() || !checkedCommand(viewClipLauncher))
        return fail("the normal command did not show the clip launcher");
    const auto find = [](auto&& self, juce::Component& component, const char* id) -> juce::Component* {
        if (component.getComponentID() == id) return &component;
        for (auto* child : component.getChildren())
            if (auto* found = self(self, *child, id)) return found;
        return nullptr;
    };
    const auto button = [&](const char* id) { return dynamic_cast<juce::TextButton*>(find(find, *view, id)); };
    auto* table = dynamic_cast<juce::TableListBox*>(find(find, *view, "launcher-grid"));
    auto* name = dynamic_cast<juce::TextEditor*>(find(find, *view, "launcher-scene-name"));
    auto* status = dynamic_cast<juce::Label*>(find(find, *view, "launcher-status"));
    auto* add = button("launcher-add-scene");
    auto* close = button("launcher-close");
    if (!table || !name || !status || !add || !close || !add->isEnabled()) return fail("the required grid controls were unavailable");
    auto* choice = find(find, *view, "launcher-scene-choice");
    if (!choice || add->getX() - choice->getRight() != SettingsPanel::padding ||
        add->getHeight() != SettingsPanel::rowHeight || choice->getY() != add->getY())
        return fail("scene choice and New scene spacing");
    const auto client = view->getScreenBounds();
    const auto footer = close->getScreenBounds();
    if (footer.getWidth() != settingsButtonWidth || footer.getHeight() != settingsFooterHeight ||
        client.getRight() - footer.getRight() != SettingsPanel::padding ||
        client.getBottom() - footer.getBottom() != SettingsPanel::padding)
        return fail("the Close button did not meet the settings layout measurements");
    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_CLIP_LAUNCHER_SCREENSHOTS", {});
    const auto capture = [&](juce::Component& target, juce::String filename) {
        if (!juce::File::isAbsolutePath(folder)) return true;
        const juce::File output(folder);
        if (output.createDirectory().failed()) return false;
        auto stream = output.getChildFile(filename).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(target.createComponentSnapshot(target.getLocalBounds()), *stream);
    };
    auto* sceneTools = button("launcher-scene-tools");
    auto* clipTools = button("launcher-clip-tools");
    if (!sceneTools || !clipTools || !clipTools->getToggleState() || name->isVisible() ||
        !capture(*view, "launcher-empty.png")) return fail("empty grid and tool selector");
    add->onClick();
    const auto firstGrid = session.arrangement().clipLauncher;
    if (!firstGrid || firstGrid->scenes.size() != 1) return fail("the new scene was not added");
    const auto scene = firstGrid->scenes.front().id;
    const auto* firstCell = table->getCellComponent(2, 0);
    const auto* secondCell = table->getCellComponent(2, 1);
    if (!firstCell || !secondCell || firstCell->getTitle() == secondCell->getTitle() ||
        !firstCell->getTitle().contains(firstGrid->scenes.front().name) ||
        !firstCell->getTitle().contains(tr("Empty")))
        return fail("empty cells need distinct accessible row and scene names");

    const auto moveCell = [&](int fromColumn, int fromRow, int key, int column, int row) {
        auto* from = table->getCellComponent(fromColumn, fromRow);
        if (!from || !from->keyPressed(juce::KeyPress(key))) return false;
        auto* to = table->getCellComponent(column, row);
        auto* handler = to ? to->getAccessibilityHandler() : nullptr;
        return handler && handler->getTitle() == to->getTitle() &&
               handler->getTitle().contains(tr("Selected")) && to->hasKeyboardFocus(false);
    };
    if (!moveCell(2, 0, juce::KeyPress::downKey, 2, 1) ||
        !moveCell(2, 1, juce::KeyPress::upKey, 2, 0)) return fail("keyboard focus and accessible launcher row selection");

    const auto sourceClip = before.clips.front();
    const auto audioPoint = juce::Point<int>{timeline.xAt(sourceClip.start + sourceClip.duration() * 0.5),
        timeline.trackTop(sourceClip.track) + timeline.trackHeight(sourceClip.track) / 2};
    const auto midiPoint = juce::Point<int>{timeline.xAt(0.35),
        timeline.trackTop(midiRow) + timeline.trackHeight(midiRow) / 2};
    const auto time = juce::Time::getCurrentTime();
    const auto event = [&](juce::Point<int> point) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point.toFloat(),
            juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier,
            0, 0, 0, 0, 0, &timeline, &timeline, time, point.toFloat(), time, 1, false);
    };
    const juce::DragAndDropTarget::SourceDetails payload("udaw-launcher-clip", &timeline, {});
    const auto drop = [&](juce::Point<int> point, int targetRow) {
        auto* target = dynamic_cast<juce::DragAndDropTarget*>(table->getCellComponent(2, targetRow));
        if (!target || !target->isInterestedInDragSource(payload)) return false;
        const auto down = event(point);
        timeline.mouseDown(down);
        if (!timeline.launcherDrag) return false;
        target->itemDropped(payload);
        timeline.mouseUp(down);
        return true;
    };

    const auto initialRevision = session.revision();
    if (!drop(midiPoint, sourceClip.track) || session.revision() != initialRevision ||
        status->getText() != tr("Drop MIDI clips on an instrument track."))
        return fail("the cell did not reject an incompatible typed drag");
    if (!drop(audioPoint, sourceClip.track))
        return fail("the audio drag did not reach the selected destination cell");
    const auto gridWithAudio = session.arrangement().clipLauncher;
    const auto* filled = studio::findLauncherCell(gridWithAudio->scenes.front(), before.tracks[static_cast<size_t>(sourceClip.track)].id);
    if (!filled || !studio::findLauncherSource(*gridWithAudio, *filled)) return fail("the drop did not fill the audio cell");

    if (!checkShortDialog(*view, "Clip Launcher")) return fail("short display keyboard workflow");
    auto* listen = button("launcher-preview");
    if (!listen || !listen->isShowing() || !listen->isEnabled()) return fail("the filled cell could not be previewed");
    listen->onClick();
    if (!dispatchWindowMessagesUntil([&] { return session.isPreviewingAudio(); }))
        return fail("the preview worker did not audition the audio cell");
    stopSoundPreview();
    if (!drop(midiPoint, midiRow)) return fail("the MIDI drag did not reach the instrument cell");
    const auto gridWithMidi = session.arrangement().clipLauncher;
    const auto* midiCell = studio::findLauncherCell(gridWithMidi->scenes.front(), midiId);
    if (!midiCell || !std::holds_alternative<MidiClip>(*studio::findLauncherSource(*gridWithMidi, *midiCell)))
        return fail("the same-type MIDI drag did not create a MIDI source");

    add->onClick();
    const auto added = session.arrangement().clipLauncher;
    if (added->scenes.size() != 2) return fail("the second scene was not created");
    const auto second = added->scenes.back().id;
    sceneTools->onClick();
    if (!name->isShowing() || listen->isShowing() || !sceneTools->getToggleState()) return fail("scene editing mode");
    name->setText("Chorus", false);
    button("launcher-rename-scene")->onClick();
    button("launcher-earlier")->onClick();
    const auto edited = session.arrangement().clipLauncher;
    if (edited->scenes.front().id != second || edited->scenes.front().name != "Chorus" || edited->scenes.back().id != scene)
        return fail("scene controls did not rename and reorder by stable ID");

    if (!moveCell(2, 0, juce::KeyPress::rightKey, 3, 0) ||
        !moveCell(3, 0, juce::KeyPress::leftKey, 2, 0)) return fail("keyboard focus and accessible launcher scene selection");
    sceneTools->onClick();
    if (!capture(*view, "clip-launcher.png")) return fail("scene controls snapshot");
    clipTools->onClick();
    if (name->isShowing() || !button("launcher-use-selection") || !button("launcher-use-selection")->isShowing()) return fail("return to clip controls");
    for (const auto theme : {AppPreferences::ColourScheme::oceanBlue, AppPreferences::ColourScheme::windowsLight})
    {
        const auto previous = interfaceColours;
        const juce::ScopeGuard restore {[&] { interfaceColours = previous; }};
        interfaceColours = colourPalettes[static_cast<size_t>(theme)];
        ClipLauncherView sample(session.arrangement());
        auto* gridTable = dynamic_cast<juce::TableListBox*>(find(find, sample, "launcher-grid"));
        if (!gridTable) return fail("themed grid");
        auto& header = gridTable->getHeader();
        const auto image = header.createComponentSnapshot(header.getLocalBounds());
        if (header.getNumColumns(true) != 3 || header.getColumnName(2) != "Chorus" ||
            header.getColumnName(3) != firstGrid->scenes.front().name || header.getSortColumnId() != 0)
            return fail("header order");
        for (int i = 0; i < 3; ++i)
        {
            const auto column = header.getColumnPosition(i);
            if (image.getPixelAt(column.getX() + 3, 3) != panel ||
                image.getPixelAt(column.getRight() - 1, 3) != grid ||
                image.getPixelAt(column.getX() + 3, header.getHeight() - 1) != grid)
                return fail("header palette or separator");
        }
        if (!capture(sample, theme == AppPreferences::ColourScheme::oceanBlue ?
                             "launcher-ocean.png" : "launcher-light.png")) return fail("theme capture");
    }
    close->onClick();
    clipLauncherWindow.reset();
    for (int i = 0; i < 8; ++i)
        if (!session.undo()) return fail("the launcher edit history stopped before the opening state");
    const auto restored = session.arrangement();
    if (restored.clipLauncher || restored.clips != before.clips || restored.midiClips != before.midiClips ||
        restored.tracks.size() != before.tracks.size()) return fail("Undo did not restore the opening arrangement");
    midiEdited();
   #endif
    return true;
}
}
