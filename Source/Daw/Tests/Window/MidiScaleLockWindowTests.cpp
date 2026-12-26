#include "../../Editor/Editor.h"
#include "DispatchWindowMessages.h"
#include "FindSettingsControl.h"

namespace studio::app
{
bool Editor::testMidiScaleLockWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* check) { std::fprintf(stderr, "Scale Lock window: %s\n", check); return false; };
    const auto initial = session.arrangement();
    TempoChange c{1, 120, {1, 4}}, d{2, 120, {1, 4}}, chromatic{3, 120, {1, 4}};
    c.overrides.key = {0, 0};
    d.overrides.key = {2, 0};
    if (!session.setTempoChange(1, c) || !session.setTempoChange(2, d) || !session.setTempoChange(3, chromatic))
        return fail("could not stage the three Override Track sections");
    const auto row = session.addTrack("Scale Lock test", true);
    if (row < 0) return fail("could not add an instrument track");
    const auto track = session.arrangement().tracks[static_cast<size_t>(row)].id;
    const MidiClip clip{juce::Uuid{}, track, "Scale Lock test", 0, 4, std::make_shared<MidiPattern>()};
    if (!session.putMidiClip(clip)) return fail("could not stage the piano roll");
    midiEdited();
    const auto mode = [&] { return session.arrangement().tracks[static_cast<size_t>(row)].midiScaleLock; };
    const auto open = [&]() -> juce::ComboBox* {
        showTrackSettings(row);
        auto* form = settingsWindow ? settingsWindow->getContentComponent() : nullptr;
        auto* tabs = form ? findSettingsControl<juce::TabbedComponent>(*form) : nullptr;
        if (!tabs) return nullptr;
        const auto index = tabs->getTabNames().indexOf(tr("MIDI Processing"));
        if (index < 0) return nullptr;
        tabs->setCurrentTabIndex(index);
        auto* page = tabs->getTabContentComponent(index);
        return page ? findSettingsControl<juce::ComboBox>(*page, tr("Scale Lock")) : nullptr;
    };
    const auto close = juce::ScopeGuard{[&] { if (settingsWindow) settingsWindow->exitModalState(0); }};
    auto* scale = open();
    if (!scale || !scale->isShowing() || scale->getNumItems() != 3 || scale->getSelectedId() != 1)
        return fail("Scale Lock was unavailable in Track Settings");
    scale->setSelectedId(3, juce::sendNotificationSync);
    auto* form = settingsWindow->getContentComponent();
    auto* cancel = findSettingsControl<juce::TextButton>(*form, tr("Cancel"));
    if (!cancel || mode() != ScaleLockMode::editingAndLive) return fail("live lock was not previewed");
    cancel->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !settingsWindow; }) || mode() != ScaleLockMode::highlight)
        return fail("Cancel did not restore Highlight only");

    scale = open();
    if (!scale) return fail("could not reopen Scale Lock");
    scale->setSelectedId(2, juce::sendNotificationSync);
    form = settingsWindow->getContentComponent();
    auto* ok = findSettingsControl<juce::TextButton>(*form, tr("OK"));
    auto* tap = findSettingsControl<juce::ComboBox>(*form, tr("Record MIDI"));
    juce::Label* label = nullptr;
    for (auto* child : scale->getParentComponent()->getChildren())
        if (auto* field = dynamic_cast<juce::Label*>(child); field && field->getText() == tr("Scale Lock"))
            label = field;
    if (!ok || !tap || !label || label->getWidth() != SettingsPanel::labelWidth ||
        label->getHeight() != SettingsPanel::rowHeight || scale->getHeight() != SettingsPanel::rowHeight ||
        scale->getX() - label->getRight() != SettingsPanel::padding || scale->getY() != label->getY() ||
        tap->getY() - scale->getBottom() != SettingsPanel::padding || tap->getX() != scale->getX() ||
        tap->getRight() != scale->getRight())
        return fail("unexpected Scale Lock controls or alignment");
    const auto folder = juce::SystemStats::getEnvironmentVariable("UDAW_SCALE_LOCK_SCREENSHOTS", {});
    const auto capture = [&](const char* file, juce::Component& target, juce::Rectangle<int> area) {
        if (!juce::File::isAbsolutePath(folder)) return true;
        const juce::File output(folder);
        if (output.createDirectory().failed()) return false;
        auto stream = output.getChildFile(file).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(target.createComponentSnapshot(area), *stream);
    };
    if (!capture("scale-lock-settings.png", *form, form->getLocalBounds())) return fail("could not capture Scale Lock settings");
    if (juce::File::isAbsolutePath(folder))
    {
        const auto field = form->getLocalArea(scale, scale->getLocalBounds());
        const auto caption = form->getLocalArea(label, label->getLocalBounds());
        std::fprintf(stderr, "Scale Lock field %d,%d %dx%d, label %d,%d %dx%d, text %dpx\n",
                     field.getX(), field.getY(), field.getWidth(), field.getHeight(),
                     caption.getX(), caption.getY(), caption.getWidth(), caption.getHeight(),
                     juce::GlyphArrangement::getStringWidthInt(label->getFont(), label->getText()));
    }
    ok->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !settingsWindow; }) || mode() != ScaleLockMode::editing)
        return fail("could not apply Lock note editing");
    runCommand(editUndo);
    if (mode() != ScaleLockMode::highlight) return fail("the settings change was not one Undo entry");
    runCommand(editRedo);
    if (mode() != ScaleLockMode::editing) return fail("Redo did not restore scale lock");

    openPianoRoll(row, clip.id, 0);
    if (!pianoRoll.isVisible()) return fail("could not open the piano roll");
    pianoRoll.restoreView(16, (127 - 61) * 18 - 60, false);
    const auto click = [&](double beat, bool control = false) {
        const auto height = 18;
        const juce::Point<float> point(static_cast<float>(pianoRoll.xAtBeat(beat) + 1),
                                     static_cast<float>((127 - 61) * height - pianoRoll.pitchScroll() + height / 2));
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&](int mods) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys(mods),
                                    0, 0, 0, 0, 0, &pianoRoll, &pianoRoll, now, point, now, 1, false);
        };
        pianoRoll.mouseDown(event(juce::ModifierKeys::leftButtonModifier |
                                  (control ? juce::ModifierKeys::ctrlModifier : 0)));
        pianoRoll.mouseUp(event(0));
    };
    click(0.25);
    click(1.0);
    click(2.25);
    const auto afterPointer = findMidiClip(clip.id);
    if (!afterPointer || afterPointer->pattern->notes.size() != 3 ||
        afterPointer->pattern->notes[0].key != 60 || afterPointer->pattern->notes[1].key != 61 ||
        afterPointer->pattern->notes[1].beat != 1 || afterPointer->pattern->notes[2].key != 61)
        return fail("pointer entry did not follow the key at the section boundary or chromatic fallback");

    click(0.75, true);
    auto* pitches = findSettingsControl<juce::Viewport>(pianoRoll.noteNames(), "MIDI note names");
    auto* keyboard = pitches ? pitches->getViewedComponent() : nullptr;
    if (!keyboard) return fail("could not find the focusable piano keys");
    keyboard->grabKeyboardFocus();
    keyboard->focusGained(juce::Component::focusChangedDirectly);
    const auto keyName = [](int pitch) { return juce::MidiMessage::getMidiNoteName(pitch, true, true, 4); };
    int focused = 0;
    while (focused < 128 && keyboard->getTitle() != keyName(focused)) ++focused;
    if (focused == 128) return fail("the keyboard did not announce its focused note");
    while (focused != 61)
    {
        const auto up = focused < 61;
        if (!keyboard->keyPressed(juce::KeyPress(up ? juce::KeyPress::upKey : juce::KeyPress::downKey)))
            return fail("keyboard pitch navigation was unavailable");
        focused += up ? 1 : -1;
    }
    if (keyboard->getTitle() != keyName(61) || !keyboard->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)))
        return fail("the focused piano key could not enter a note");
    const auto afterKeyboard = findMidiClip(clip.id);
    if (!afterKeyboard || afterKeyboard->pattern->notes.size() != 4 ||
        afterKeyboard->pattern->notes.back().beat != 0.75 || afterKeyboard->pattern->notes.back().key != 60)
        return fail("keyboard entry did not apply Scale Lock");
    const auto area = getLocalArea(&headers, pianoRoll.noteNames().getBounds()).withX(0).withWidth(getWidth());
    if (!capture("scale-lock-piano-roll.png", *this, area)) return fail("could not capture the scale-locked piano roll");
    runCommand(editUndo);
    if (findMidiClip(clip.id) != afterPointer) return fail("keyboard entry did not make one Undo entry");
    runCommand(editRedo);
    if (findMidiClip(clip.id) != afterKeyboard) return fail("Redo did not restore the locked note");
    closePianoRoll();
    for (int edit = 0; edit < 10; ++edit)
        if (!session.undo()) return fail("could not restore the scale fixture");
    const auto restored = session.arrangement();
    if (restored.midiClips != initial.midiClips || restored.tracks.size() != initial.tracks.size() ||
        restored.tempoChanges != initial.tempoChanges) return fail("the scale fixture did not restore the arrangement");
    midiEdited();
   #endif
    return true;
}
}
