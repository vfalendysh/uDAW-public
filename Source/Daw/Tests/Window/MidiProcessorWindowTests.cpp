#include "../../Editor/Editor.h"
#include "DispatchWindowMessages.h"
#include "FindSettingsControl.h"

namespace studio::app
{
bool Editor::testMidiProcessingSettings()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* check) { std::fprintf(stderr, "MIDI Processing settings: %s\n", check); return false; };
    const auto row = session.addTrack("MIDI Processing test", true);
    if (row < 0) return fail("could not stage an instrument track");
    midiEdited();
    const auto saved = [&] { return session.arrangement().tracks[static_cast<size_t>(row)].midiProcessors; };
    const auto opening = saved();
    const auto open = [&]() -> juce::Component* {
        showTrackSettings(row);
        auto* form = settingsWindow ? settingsWindow->getContentComponent() : nullptr;
        auto* tabs = form ? findSettingsControl<juce::TabbedComponent>(*form) : nullptr;
        if (!tabs) return nullptr;
        const auto index = tabs->getTabNames().indexOf(tr("MIDI Processing"));
        if (index < 0) return nullptr;
        tabs->setCurrentTabIndex(index);
        return tabs->getTabContentComponent(index);
    };
    const auto find = [](auto&& self, juce::Component& root, const char* id) -> juce::Component* {
        if (root.getComponentID() == id) return &root;
        for (auto* child : root.getChildren())
            if (auto* found = self(self, *child, id)) return found;
        return nullptr;
    };
    const auto guardedClose = juce::ScopeGuard{[&] {
        if (settingsWindow) settingsWindow->exitModalState(0);
    }};
    auto* page = open();
    if (!page) return fail("could not open Track Settings to the MIDI Processing tab");
    const auto button = [&](const char* id) { return dynamic_cast<juce::TextButton*>(find(find, *page, id)); };
    auto* add = button("midi-processor-add");
    auto* tap = dynamic_cast<juce::ComboBox*>(find(find, *page, "midi-record-tap"));
    auto* list = dynamic_cast<juce::ListBox*>(find(find, *page, "midi-processor-list"));
    if (!add || !tap || !list || !tap->isShowing() || list->getNumRowsOnScreen() < 2)
        return fail("the chain controls were unavailable");
    add->onClick();
    tap->setSelectedId(2, juce::sendNotificationSync);
    auto* cancel = findSettingsControl<juce::TextButton>(*settingsWindow->getContentComponent(), tr("Cancel"));
    if (!cancel || saved().slots.size() != 1 || saved().tap != MidiProcessorSettings::Tap::processed)
        return fail("the draft did not preview processor and tap changes");
    cancel->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !settingsWindow; }) || saved() != opening)
        return fail("Cancel did not restore the opening chain");

    page = open();
    if (!page) return fail("could not reopen the MIDI Processing tab");
    add = button("midi-processor-add");
    tap = dynamic_cast<juce::ComboBox*>(find(find, *page, "midi-record-tap"));
    list = dynamic_cast<juce::ListBox*>(find(find, *page, "midi-processor-list"));
    auto* up = button("midi-processor-up");
    auto* down = button("midi-processor-down");
    auto* bypass = button("midi-processor-bypass");
    auto* remove = button("midi-processor-remove");
    if (!add || !tap || !list || !up || !down || !bypass || !remove) return fail("the rack actions were unavailable");
    add->onClick();
    add->onClick();
    const auto beforeOrder = saved();
    if (beforeOrder.slots.size() != 2 || beforeOrder.slots[0].id == beforeOrder.slots[1].id || !up->isEnabled())
        return fail("new slots did not receive distinct stable IDs");
    up->onClick();
    bypass->onClick();
    tap->setSelectedId(2, juce::sendNotificationSync);
    const auto draft = saved();
    if (draft.slots.size() != 2 || draft.slots[0].id != beforeOrder.slots[1].id ||
        draft.slots[1].id != beforeOrder.slots[0].id || !draft.slots[0].bypassed ||
        draft.tap != MidiProcessorSettings::Tap::processed)
        return fail("moving or bypassing changed slot identity or record tap");
    list->selectRow(1);
    remove->onClick();
    const auto applied = saved();
    if (applied.slots.size() != 1 || applied.slots[0] != draft.slots[0]) return fail("the selected slot was not removed");
    add->onClick();
    auto* processor = dynamic_cast<juce::ComboBox*>(find(find, *page, "midi-processor-type"));
    if (!processor || !processor->isEnabled()) return fail("no processor choice for the selected slot");
    processor->setSelectedId(5, juce::sendNotificationSync);
    list->selectRow(0);
    processor->setSelectedId(22, juce::sendNotificationSync);
    bypass->onClick();
    down->onClick();
    up->onClick();
    const auto expected = saved();
    if (expected.slots.size() != 2 || expected.slots.front().type != "udaw.midi.seeded-melody" ||
        expected.slots.front().bypassed || expected.slots.front().state != "3")
        return fail("Seeded Melody did not keep its seed while moving");
    if (expected.slots.size() != 2 || expected.slots.back().type != MidiProcessorSlot::quantize ||
        expected.slots.back().state != "1/16") return fail("Live Quantize did not preview its grid");

    auto* form = settingsWindow->getContentComponent();
    auto* apply = findSettingsControl<juce::TextButton>(*form, tr("OK"));
    cancel = findSettingsControl<juce::TextButton>(*form, tr("Cancel"));
    if (!apply || !cancel) return fail("the footer actions were unavailable");
    const auto bounds = [&](const juce::Component& control) { return form->getLocalArea(&control, control.getLocalBounds()); };
    const auto field = bounds(*tap), rack = bounds(*list), firstButton = bounds(*add), applyBox = bounds(*apply),
               cancelBox = bounds(*cancel);
    const auto choice = bounds(*processor);
    if (choice.getX() != field.getX() || choice.getRight() != field.getRight() ||
        choice.getHeight() != SettingsPanel::rowHeight || choice.getY() - firstButton.getBottom() != SettingsPanel::padding)
        return fail("processor choice did not follow the shared grid");
    if (field.getHeight() != SettingsPanel::rowHeight || field.getRight() != rack.getRight() ||
        field.getX() - rack.getX() != SettingsPanel::labelWidth + SettingsPanel::padding ||
        rack.getY() - field.getBottom() != SettingsPanel::padding ||
        firstButton.getY() - rack.getBottom() != SettingsPanel::padding ||
        firstButton.getHeight() != SettingsPanel::rowHeight || firstButton.getX() != rack.getX() ||
        applyBox.getWidth() != settingsButtonWidth || cancelBox.getWidth() != settingsButtonWidth ||
        applyBox.getHeight() != settingsFooterHeight || cancelBox.getHeight() != settingsFooterHeight ||
        applyBox.getY() != cancelBox.getY() || applyBox.getX() - cancelBox.getRight() != SettingsPanel::padding ||
        form->getWidth() - applyBox.getRight() != SettingsPanel::padding ||
        form->getHeight() - applyBox.getBottom() != SettingsPanel::padding)
        return fail("unexpected field, rack, or footer geometry");
    auto previous = firstButton;
    for (auto* action : {up, down, bypass, remove})
    {
        const auto box = bounds(*action);
        if (box.getX() - previous.getRight() != SettingsPanel::padding || box.getY() != previous.getY() ||
            box.getHeight() != previous.getHeight() || box.getWidth() != previous.getWidth())
            return fail("rack buttons did not share a baseline and gutter");
        previous = box;
    }
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_MIDI_PROCESSING_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(path))
    {
        const juce::File folder(path);
        if (folder.createDirectory().failed()) return fail("could not create the screenshot folder");
        auto stream = folder.getChildFile("midi-processing.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(form->createComponentSnapshot(form->getLocalBounds()), *stream))
            return fail("could not capture the MIDI Processing tab");
        const auto log = [](const char* name, juce::Rectangle<int> area) {
            std::fprintf(stderr, "%s MIDI Processing bounds %d,%d %dx%d\n", name, area.getX(), area.getY(),
                         area.getWidth(), area.getHeight());
        };
        log("client", form->getLocalBounds());
        log("tap", field);
        log("processor", choice);
        log("rack", rack);
        log("rack button", firstButton);
        log("OK", applyBox);
        log("Cancel", cancelBox);
    }
    apply->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !settingsWindow; }) || saved() != expected)
        return fail("OK did not keep the chain and record tap");
    runCommand(editUndo);
    if (saved() != opening) return fail("OK did not make one Undo entry");
    runCommand(editRedo);
    if (saved() != expected) return fail("Redo did not restore the slot order or tap");
    if (!session.undo() || !session.undo()) return fail("could not restore the fixture");
    midiEdited();
   #endif
    return true;
}
}
