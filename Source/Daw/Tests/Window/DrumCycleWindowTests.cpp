#include "../../Editor/Editor.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
bool Editor::testDrumCycles()
{
   #if JUCE_WINDOWS
    const auto fail = [](const char* reason) { std::fprintf(stderr, "Drum steps window: %s\n", reason); return false; };
    const auto original = session.arrangement();
    DrumSteps steps;
    steps.rows[0][0] = {98, 2, 80};
    steps.rows[1][2] = {110};
    steps.lanes[1].count = 7;
    for (int index = 0; index < steps.columns; index += 2)
        steps.rows[2][static_cast<size_t>(index)] = {index % 4 == 0 ? 91 : 63};
    juce::Uuid id;
    if (!session.placeLoopPattern("Cycle test", patternFromSteps(steps), 0, {}, true, original.revision, id, steps))
        return fail("create pattern");
    midiEdited();
    const auto fixture = findMidiClip(id);
    const auto modal = [] {
        return dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    };
    const auto guard = juce::ScopeGuard{[&] { if (auto* window = modal()) window->exitModalState(0); }};
    const auto get = [&](const char* name) {
        const auto visit = [&](auto&& self, juce::Component& item) -> juce::Component* {
            if (item.getComponentID() == name) return &item;
            for (auto* child : item.getChildren())
                if (auto* result = self(self, *child)) return result;
            return nullptr;
        };
        return modal() ? visit(visit, *modal()->getContentComponent()) : nullptr;
    };
    const auto slider = [&](const char* name) { return dynamic_cast<juce::Slider*>(get(name)); };
    const auto press = [&](const char* name) {
        auto* button = dynamic_cast<juce::TextButton*>(get(name));
        if (!button || !button->isEnabled()) return false;
        button->onClick();
        return dispatchWindowMessagesUntil([&] { return !modal(); });
    };
    const auto staged = session.revision();
    showDrumSteps(fixture);
    auto* columns = slider("pattern-steps");
    auto* pages = dynamic_cast<juce::ComboBox*>(get("step-page"));
    if (!columns || !pages) return fail("open");
    columns->setValue(128, juce::sendNotificationSync);
    if (pages->getNumItems() != 8) return fail("128 step pages");
    pages->setSelectedItemIndex(7, juce::sendNotificationSync);
    if (!slider("hit-velocity") || slider("hit-velocity")->getValue() != 0) return fail("last page");
    slider("hit-velocity")->setValue(123, juce::sendNotificationSync);
    if (!press("step-cancel") || session.revision() != staged || findMidiClip(id) != fixture)
        return fail("cancel");
    showDrumSteps(fixture);
    auto* count = slider("lane-steps");
    auto* phase = slider("lane-phase");
    auto* direction = dynamic_cast<juce::ComboBox*>(get("lane-direction"));
    auto* gate = slider("hit-gate");
    auto* shift = slider("hit-shift");
    auto* apply = get("step-apply");
    auto* cancel = get("step-cancel");
    if (!count || !phase || !direction || !gate || !shift || !apply || !cancel) return fail("missing controls");
    count->setValue(5, juce::sendNotificationSync);
    phase->setValue(2, juce::sendNotificationSync);
    direction->setSelectedItemIndex(2, juce::sendNotificationSync);
    phase->setValue(0, juce::sendNotificationSync);
    direction->setSelectedItemIndex(0, juce::sendNotificationSync);
    gate->setValue(50, juce::sendNotificationSync);
    shift->setValue(25, juce::sendNotificationSync);
    if (count->getHeight() != SettingsPanel::rowHeight || phase->getY() - count->getBottom() != SettingsPanel::padding ||
        shift->getY() - gate->getBottom() != SettingsPanel::padding ||
        apply->getWidth() != settingsButtonWidth || apply->getHeight() != settingsFooterHeight ||
        cancel->getWidth() != apply->getWidth() || cancel->getHeight() != apply->getHeight() ||
        apply->getY() != cancel->getY() || apply->getX() - cancel->getRight() != SettingsPanel::padding)
        return fail("geometry");
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_DRUM_STEPS_SCREENSHOTS", {});
    if (juce::File::isAbsolutePath(path))
    {
        const juce::File folder(path);
        auto* view = modal()->getContentComponent();
        if (folder.createDirectory().failed()) return fail("screenshot folder");
        auto stream = folder.getChildFile("drum-steps.png").createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed() ||
            !juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *stream))
            return fail("screenshot");
        std::fprintf(stderr, "Steps %dx%d, rows %d, buttons %dx%d, gap %d\n", view->getWidth(), view->getHeight(),
                     count->getHeight(), apply->getWidth(), apply->getHeight(), apply->getX() - cancel->getRight());
    }
    steps.lanes[0].count = 5;
    steps.rows[0][0].gate = 50;
    steps.rows[0][0].shift = 25;
    if (!press("step-apply")) return fail("apply");
    const auto edited = findMidiClip(id);
    if (!edited || !edited->steps || *edited->steps != steps || *edited->pattern != patternFromSteps(steps) ||
        !session.undo() || findMidiClip(id) != fixture || !session.redo() || findMidiClip(id) != edited ||
        !session.undo() || !session.undo() || session.arrangement().midiClips != original.midiClips ||
        session.arrangement().tracks.size() != original.tracks.size()) return fail("undo or redo");
    midiEdited();
   #endif
    return true;
}
}
