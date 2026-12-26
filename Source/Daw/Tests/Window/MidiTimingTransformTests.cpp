#include "../../Editor/Editor.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
bool Editor::testMidiTimingTransformWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* check) { std::fprintf(stderr, "Note timing window: %s\n", check); return false; };
    const auto initial = session.arrangement();
    const auto row = session.addTrack("Note timing test", true);
    if (row < 0) return fail("could not add the test track");
    const auto track = session.arrangement().tracks[static_cast<size_t>(row)].id;
    auto notes = std::make_shared<MidiPattern>();
    notes->notes = {{0.25, 0.5, 72}, {0.25, 0.5, 60}, {0.25, 0.5, 67},
                    {1.25, 0.25, 62}, {2.25, 0.25, 64}, {3.25, 0.25, 65}};
    const MidiClip fixture{juce::Uuid{}, track, "Note timing test", 0, 4, notes};
    if (!session.putMidiClip(fixture)) return fail("could not add the test pattern");
    midiEdited();
    const auto staged = session.revision();
    const auto modal = [] {
        return dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    };
    const auto closeAfterFailure = juce::ScopeGuard{[&] {
        if (auto* window = modal()) window->exitModalState(0);
    }};
    const auto get = [&](const char* id) -> juce::Component* {
        const auto find = [&](auto&& self, juce::Component& item) -> juce::Component* {
            if (item.getComponentID() == id) return &item;
            for (auto* child : item.getChildren())
                if (auto* found = self(self, *child)) return found;
            return nullptr;
        };
        auto* window = modal();
        auto* content = window ? window->getContentComponent() : nullptr;
        return content ? find(find, *content) : nullptr;
    };
    const auto select = [](juce::ComboBox& box, const char* label) {
        for (int i = 0; i < box.getNumItems(); ++i)
            if (box.getItemText(i) == tr(label))
            {
                box.setSelectedItemIndex(i, juce::sendNotificationSync);
                return true;
            }
        return false;
    };
    const auto operation = [&] { return dynamic_cast<juce::ComboBox*>(get("note-transform-operation")); };
    const auto button = [&](const char* id) { return dynamic_cast<juce::TextButton*>(get(id)); };
    const auto capture = [&](const char* name, std::initializer_list<juce::Component*> fields) {
        auto* view = modal()->getContentComponent();
        const auto client = view->getLocalBounds();
        auto* apply = button("note-transform-apply");
        auto* cancel = button("note-transform-cancel");
        auto* diagram = get("note-transform-diagram");
        if (!apply || !cancel || !diagram) return false;
        const auto top = view->getLocalArea(apply, apply->getLocalBounds());
        const auto left = view->getLocalArea(cancel, cancel->getLocalBounds());
        if (top.getWidth() != settingsButtonWidth || left.getWidth() != settingsButtonWidth ||
            top.getHeight() != settingsFooterHeight || left.getHeight() != settingsFooterHeight ||
            top.getX() - left.getRight() != SettingsPanel::padding || top.getY() != left.getY() ||
            client.getRight() - top.getRight() != SettingsPanel::padding ||
            client.getBottom() - top.getBottom() != SettingsPanel::padding) return false;
        auto previous = juce::Rectangle<int>{};
        auto maximumCaptionWidth = 0;
        for (auto* field : fields)
        {
            if (!field || !field->isShowing()) return false;
            const auto bounds = field->getBounds();
            const auto chart = diagram->getBounds();
            if (bounds.getHeight() != SettingsPanel::rowHeight || bounds.getRight() != chart.getRight() ||
                bounds.getX() - chart.getX() != SettingsPanel::labelWidth + SettingsPanel::padding ||
                (!previous.isEmpty() && bounds.getY() - previous.getBottom() != SettingsPanel::padding))
                return false;
            bool captionFits = false;
            for (auto* child : field->getParentComponent()->getChildren())
                if (auto* label = dynamic_cast<juce::Label*>(child); label && label->isVisible() &&
                    label->getY() == bounds.getY() && label->getWidth() == SettingsPanel::labelWidth)
                {
                    const auto ink = juce::GlyphArrangement::getStringWidthInt(label->getFont(), label->getText());
                    maximumCaptionWidth = std::max(maximumCaptionWidth, ink);
                    captionFits = ink > 0 && ink <= SettingsPanel::labelWidth - SettingsPanel::checkboxInset;
                }
            if (!captionFits) return false;
            previous = bounds;
        }
        auto* legend = get("note-transform-legend");
        if (!legend || legend->getY() - previous.getBottom() != SettingsPanel::padding ||
            diagram->getY() - legend->getBottom() != SettingsPanel::padding ||
            diagram->getHeight() < SettingsPanel::rowHeight)
            return fail("the note diagram or caption overlapped a field");
        const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_NOTE_TIMING_SCREENSHOTS", {});
        if (juce::File::isAbsolutePath(folder))
        {
            const juce::File output(folder);
            if (output.createDirectory().failed()) return false;
            auto stream = output.getChildFile(name).createOutputStream();
            if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
                !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(client), *stream)) return false;
            std::fprintf(stderr, "%s client %dx%d, footer %dx%d with %dpx gap, widest field caption %dpx\n",
                         name, client.getWidth(), client.getHeight(), top.getWidth(), top.getHeight(),
                         top.getX() - left.getRight(), maximumCaptionWidth);
        }
        return true;
    };

    const std::set<int> chord{0, 1, 2};
    const auto openStrum = [&] {
        pianoRoll.transformRequested(fixture.id, chord, 0.25);
        auto* mode = operation();
        auto* direction = dynamic_cast<juce::ComboBox*>(get("note-strum-direction"));
        auto* spread = dynamic_cast<juce::ComboBox*>(get("note-strum-spread"));
        auto* curve = dynamic_cast<juce::Slider*>(get("note-strum-curve"));
        auto* ends = dynamic_cast<juce::ComboBox*>(get("note-strum-ends"));
        if (!mode || !direction || !spread || !curve || !ends || !select(*mode, "Strum chords") ||
            !select(*direction, "High to low") || !select(*spread, "1/16") || !select(*ends, "Keep fixed")) return false;
        curve->setValue(50, juce::sendNotificationSync);
        return true;
    };
    if (!openStrum() || !capture("strum.png", {operation(), get("note-strum-direction"), get("note-strum-spread"),
                                               get("note-strum-curve"), get("note-strum-ends")}))
        return fail("could not open the Strum draft or its controls were misaligned");
    auto* preview = button("note-transform-preview");
    auto* cancel = button("note-transform-cancel");
    if (!preview || !cancel || !preview->isEnabled()) return fail("Preview and Cancel were unavailable");
    preview->onClick();
    if (!dispatchWindowMessagesUntil([&] { return session.isPreviewingAudio(); }) || session.revision() != staged)
        return fail("the Strum draft did not preview in isolation");
    cancel->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !modal() && !session.isPreviewingAudio(); }) ||
        session.revision() != staged || findMidiClip(fixture.id) != fixture)
        return fail("Cancel changed the pattern or left its preview running");

    if (!openStrum()) return fail("could not reopen the Strum draft");
    auto* apply = button("note-transform-apply");
    if (!apply || !apply->isEnabled()) return fail("Strum could not apply its changes");
    apply->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !modal(); })) return fail("Strum Apply did not close");
    const auto strum = findMidiClip(fixture.id);
    if (!strum || !strum->pattern->valid()) return fail("Strum did not produce a valid pattern");
    const auto& strummed = strum->pattern->notes;
    if (strummed != std::vector<MidiNote>{{0.25, 0.5, 72}, {0.5, 0.25, 60}, {0.3125, 0.4375, 67},
                                          {1.25, 0.25, 62}, {2.25, 0.25, 64}, {3.25, 0.25, 65}})
        return fail("Strum did not respect its direction, curve, spread, end policy, or selection");
    runCommand(editUndo);
    if (findMidiClip(fixture.id) != fixture) return fail("Strum Apply was not one Undo entry");
    runCommand(editRedo);
    if (findMidiClip(fixture.id) != strum) return fail("Redo did not restore Strum");

    pianoRoll.transformRequested(fixture.id, {3, 4, 5}, 0.25);
    auto* mode = operation();
    auto* direction = dynamic_cast<juce::ComboBox*>(get("note-ramp-direction"));
    auto* amount = dynamic_cast<juce::Slider*>(get("note-transform-amount"));
    if (!mode || !direction || !amount || !select(*mode, "Timing Ramp") || !select(*direction, "Slow down") ||
        get("note-strum-direction")->isVisible() ||
        !capture("timing-ramp.png", {mode, direction, amount}))
        return fail("could not open the Ramp draft or its controls were misaligned");
    apply = button("note-transform-apply");
    if (!apply || !apply->isEnabled()) return fail("Ramp could not apply its changes");
    apply->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !modal(); })) return fail("Ramp Apply did not close");
    const auto ramp = findMidiClip(fixture.id);
    auto expected = *strum->pattern;
    expected.notes[4].beat = 1.75;
    if (!ramp || *ramp->pattern != expected)
        return fail("Ramp did not preserve the endpoints and unselected notes");
    runCommand(editUndo);
    if (findMidiClip(fixture.id) != strum) return fail("Ramp Apply was not one Undo entry");
    runCommand(editRedo);
    if (findMidiClip(fixture.id) != ramp) return fail("Redo did not restore Ramp");
    if (!session.undo() || !session.undo() || !session.undo() || !session.undo() ||
        session.arrangement().midiClips != initial.midiClips || session.arrangement().tracks.size() != initial.tracks.size())
        return fail("the test did not restore its fixture or Cancel added history");
    midiEdited();
   #endif
    return true;
}
}
