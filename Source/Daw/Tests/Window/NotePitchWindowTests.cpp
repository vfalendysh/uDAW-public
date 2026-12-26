#include "../../Editor/Editor.h"
#include "../NotePitchFixture.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
bool Editor::testNotePitchWindow()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* message) { std::fprintf(stderr, "Note Pitch window: %s\n", message); return false; };
    const auto initial = session.arrangement();
    if (initial.clips.empty()) return fail("no track for the test source");
    const auto track = initial.clips.front().track;
    const auto dry = note_pitch_tests::phrase();
    int index = -1;
    if (session.pasteClip({dry, 3.0, 0.10, 1.90}, track, 3.0, index).isNotEmpty())
        return fail("could not stage a single-note phrase");
    const auto staged = session.arrangement();
    const auto original = staged.clips[static_cast<size_t>(index)];
    timeline.select(index, track);
    midiEdited();
    const auto window = [](const char* id) -> juce::DialogWindow* {
        auto* dialog = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
        return dialog && dialog->getComponentID() == id ? dialog : nullptr;
    };
    const auto cleanWindow = juce::ScopeGuard{[] {
        if (auto* dialog = juce::Component::getCurrentlyModalComponent()) dialog->exitModalState(0);
    }};
    const auto find = [&](const char* id, const char* windowId = "note-pitch-window") -> juce::Component* {
        auto* dialog = window(windowId);
        if (!dialog || !dialog->getContentComponent()) return nullptr;
        const auto recurse = [&](auto&& self, juce::Component& node) -> juce::Component* {
            if (node.getComponentID() == id) return &node;
            for (auto* child : node.getChildren())
                if (auto* match = self(self, *child)) return match;
            return nullptr;
        };
        return recurse(recurse, *dialog->getContentComponent());
    };
    const auto button = [&](const char* id, const char* scope = "note-pitch-window") {
        return dynamic_cast<juce::TextButton*>(find(id, scope));
    };
    const auto slider = [&](const char* id, const char* scope = "note-pitch-window") {
        return dynamic_cast<juce::Slider*>(find(id, scope));
    };
    const auto waitForNotes = [&] {
        return dispatchWindowMessagesUntil([&] {
            const auto* amount = slider("note-pitch-semitones");
            return amount && amount->isEnabled();
        });
    };
    const auto fillDraft = [&] {
        auto* start = slider("note-pitch-start");
        auto* end = slider("note-pitch-end");
        auto* semitones = slider("note-pitch-semitones");
        auto* cents = slider("note-pitch-cents");
        auto* strength = slider("note-pitch-strength");
        auto* drift = slider("note-pitch-drift");
        auto* vibrato = slider("note-pitch-vibrato");
        auto* transition = dynamic_cast<juce::ToggleButton*>(find("note-pitch-transitions"));
        if (!start || !end || !semitones || !cents || !strength || !drift || !vibrato || !transition ||
            !transition->getToggleState()) return fail("the note controls or initial transition setting were unavailable");
        auto* graph = find("note-pitch-grid");
        if (!graph || graph->getHeight() < 90) return false;
        const auto oldStart = start->getValue();
        const auto oldEnd = end->getValue();
        end->setValue(1.60, juce::sendNotificationSync);
        if (end->getValue() > 1.03 || end->getValue() < oldEnd) return fail("the end crossed the next note");
        start->setValue(0.22, juce::sendNotificationSync);
        end->setValue(0.62, juce::sendNotificationSync);
        if (std::abs(start->getValue() - 0.22) > 0.001 || std::abs(end->getValue() - 0.62) > 0.001 ||
            oldStart >= start->getValue() || oldEnd <= end->getValue()) return fail("adjusting the note bounds failed");
        semitones->setValue(7, juce::sendNotificationSync);
        cents->setValue(21, juce::sendNotificationSync);
        strength->setValue(85, juce::sendNotificationSync);
        drift->setValue(64, juce::sendNotificationSync);
        vibrato->setValue(72, juce::sendNotificationSync);
        auto* apply = button("note-pitch-apply");
        return apply && apply->isEnabled();
    };
    const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_NOTE_PITCH_SCREENSHOTS", {});
    const auto capture = [&](const char* filename, juce::Component& form) {
        if (!juce::File::isAbsolutePath(directory)) return true;
        const juce::File folder(directory);
        if (folder.createDirectory().failed()) return false;
        auto stream = folder.getChildFile(filename).createOutputStream();
        return stream && stream->setPosition(0) && stream->truncate().wasOk() &&
            juce::PNGImageFormat().writeImageToStream(form.createComponentSnapshot(form.getLocalBounds()), *stream);
    };

    if (!enabledCommand(editNotePitch)) return fail("the standard Edit note pitch command was disabled");
    runCommand(editNotePitch);
    if (!waitForNotes() || !fillDraft()) return fail("detection, bounded edge editing, or pitch controls failed");
    auto* content = window("note-pitch-window")->getContentComponent();
    const auto bounds = [&](juce::Component& node) { return content->getLocalArea(&node, node.getLocalBounds()); };
    const auto graph = bounds(*find("note-pitch-grid")), amount = bounds(*slider("note-pitch-semitones")),
               cents = bounds(*slider("note-pitch-cents")), strength = bounds(*slider("note-pitch-strength")),
               apply = bounds(*button("note-pitch-apply")), cancel = bounds(*button("note-pitch-cancel"));
    if (amount.getHeight() != SettingsPanel::rowHeight || cents.getHeight() != SettingsPanel::rowHeight ||
        strength.getHeight() != SettingsPanel::rowHeight || amount.getY() - graph.getBottom() != SettingsPanel::padding ||
        cents.getY() - amount.getBottom() != SettingsPanel::padding || strength.getY() - cents.getBottom() != SettingsPanel::padding ||
        amount.getX() != cents.getX() || cents.getX() != strength.getX() || amount.getRight() != graph.getRight() ||
        amount.getX() - graph.getX() != SettingsPanel::labelWidth + SettingsPanel::padding ||
        cancel.getY() - bounds(*button("note-pitch-preview")).getBottom() != 2 * SettingsPanel::padding ||
        apply.getWidth() != settingsButtonWidth || cancel.getWidth() != settingsButtonWidth ||
        apply.getHeight() != settingsFooterHeight || cancel.getHeight() != settingsFooterHeight ||
        apply.getY() != cancel.getY() || apply.getX() - cancel.getRight() != SettingsPanel::padding ||
        content->getWidth() - apply.getRight() != SettingsPanel::padding || content->getHeight() - apply.getBottom() != SettingsPanel::padding)
        return fail("unexpected note grid, control rows, or footer geometry");
    if (juce::File::isAbsolutePath(directory))
    {
        const auto log = [&](const char* label, juce::Rectangle<int> rect) {
            std::fprintf(stderr, "Note Pitch %s bounds %d,%d %dx%d\n", label, rect.getX(), rect.getY(),
                         rect.getWidth(), rect.getHeight());
        };
        log("client", content->getLocalBounds());
        log("grid", graph);
        log("semitones", amount);
        log("cents", cents);
        log("strength", strength);
        log("Apply", apply);
        log("Cancel", cancel);
    }
    if (!capture("note-pitch.png", *content)) return fail("could not capture the note pitch dialog");
    auto* listen = button("note-pitch-preview");
    if (!listen || !listen->isEnabled()) return fail("the processed preview was unavailable");
    listen->onClick();
    if (!dispatchWindowMessagesUntil([&] { return session.isPreviewingAudio(); }) || session.revision() != staged.revision)
        return fail("preview did not play or wrote to the arrangement");
    button("note-pitch-cancel")->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !window("note-pitch-window") && !session.isPreviewingAudio(); }) ||
        session.snapshot() != staged.clips || session.revision() != staged.revision)
        return fail("Cancel did not discard the draft");

    runCommand(editNotePitch);
    if (!waitForNotes() || !fillDraft()) return fail("could not reopen the note pitch draft");
    button("note-pitch-apply")->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !window("note-pitch-window") && !stretchBusy; }))
        return fail("the detailed note render did not finish");
    const auto applied = session.snapshot();
    const auto& changed = applied[static_cast<size_t>(index)];
    if (!changed.hasProcessHistory() || changed.processHistory->steps.size() != 1 ||
        changed.processHistory->original != dry || changed.duration() != original.duration() || changed.start != original.start)
        return fail("Apply did not retain the source, note edit, and clip bounds");
    const auto& detail = changed.processHistory->steps.front().noteDetail;
    if (!detail || detail->cents != 21 || detail->strength < 0.84f || detail->drift < 0.63f ||
        detail->vibrato < 0.71f || !detail->preserveTransitions)
        return fail("Apply did not write the per-note settings");
    runCommand(editUndo);
    if (session.snapshot() != staged.clips) return fail("the note pitch edit was not one Undo entry");
    runCommand(editRedo);
    if (session.snapshot() != applied) return fail("Redo did not restore the note pitch edit");

    timeline.select(index, track);
    runCommand(editClipProcessHistory);
    auto* centsHistory = slider("pitch-history-cents", "clip-process-history-window");
    auto* enable = dynamic_cast<juce::ToggleButton*>(find("pitch-history-enable", "clip-process-history-window"));
    auto* historyApply = button("pitch-history-apply", "clip-process-history-window");
    if (!centsHistory || !enable || !historyApply || centsHistory->getValue() != 21 ||
        !enable->getToggleState() || !capture("note-pitch-history.png", *window("clip-process-history-window")->getContentComponent()))
        return fail("processing history did not show the note settings");
    centsHistory->setValue(-17, juce::sendNotificationSync);
    enable->setToggleState(false, juce::dontSendNotification);
    enable->onClick();
    historyApply->onClick();
    if (!dispatchWindowMessagesUntil([&] { return !window("clip-process-history-window") && !stretchBusy; }))
        return fail("the processing-history rebuild did not finish");
    const auto bypassed = session.snapshot()[static_cast<size_t>(index)];
    if (!bypassed.hasProcessHistory() || bypassed.source != dry || bypassed.processHistory->steps.front().enabled ||
        !bypassed.processHistory->steps.front().noteDetail || bypassed.processHistory->steps.front().noteDetail->cents != -17)
        return fail("history did not edit and bypass the selected step");
    if (!session.undo() || session.snapshot() != applied || !session.undo() || !session.undo() ||
        session.snapshot() != initial.clips)
        return fail("the fixture did not restore the original arrangement");
    timeline.select(0, track);
    midiEdited();
   #endif
    return true;
}
}
