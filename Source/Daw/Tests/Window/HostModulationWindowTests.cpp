#include "../../Editor/Editor.h"
#include "../../HostModulationView.h"
#include "FindSettingsControl.h"
#include <cstdio>

#include "ShortDialogChecks.h"

namespace studio::app
{
bool Editor::testHostModulation()
{
    const auto fail = [](const char* message) { std::fprintf(stderr, "Host Modulation window: %s\n", message); return false; };
    const auto index = session.addTrack();
    if (index < 0) return fail("could not establish target track");
    midiEdited();
    timeline.select(-1, index);
    const auto revision = session.revision();
    const auto view = []() -> HostModulationView* {
        auto* window = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
        return window && window->getComponentID() == "host-modulation-window" ?
            dynamic_cast<HostModulationView*>(window->getContentComponent()) : nullptr;
    };
    const auto cleanup = juce::ScopeGuard{[&] {
        if (auto* current = view())
            if (auto* window = current->findParentComponentOfClass<juce::DialogWindow>()) window->exitModalState(0);
    }};
    const auto click = [&](const char* caption) {
        auto* current = view();
        auto* button = current ? findSettingsControl<juce::TextButton>(*current, tr(caption)) : nullptr;
        if (!button || !button->isShowing() || !button->isEnabled() || button->getWidth() < 75 ||
            button->getHeight() < SettingsPanel::rowHeight || !button->getParentComponent()->getLocalBounds().contains(button->getBounds()))
            return false;
        button->onClick();
        return true;
    };
    runCommand(trackHostModulation);
    if (!view() || !click("Add source")) return fail("the normal command did not present an editable source");
    auto* current = view();
    auto* shape = findSettingsControl<juce::Component>(*current, tr("Draw modulation shape"));
    auto* source = findSettingsControl<juce::ComboBox>(*current, tr("Source type"));
    auto* period = findSettingsControl<juce::ComboBox>(*current, tr("Period (quarter notes)"));
    auto* target = findSettingsControl<juce::ComboBox>(*current, tr("Target control"));
    auto* assignment = findSettingsControl<juce::ComboBox>(*current, tr("Assignment"));
    auto* depth = findSettingsControl<juce::Slider>(*current, tr("Depth (%)"));
    auto* apply = findSettingsControl<juce::TextButton>(*current, tr("Apply"));
    auto* cancel = findSettingsControl<juce::TextButton>(*current, tr("Cancel"));
    if (!shape || !source || !period || !target || !assignment || !depth || !apply || !cancel ||
        shape->getHeight() != 126 || target->getHeight() != SettingsPanel::rowHeight ||
        target->getX() != depth->getX() || target->getX() != assignment->getX() ||
        apply->getHeight() != settingsFooterHeight || apply->getWidth() != settingsButtonWidth ||
        apply->getX() - cancel->getRight() != SettingsPanel::padding)
        return fail("source and target rows or footer do not follow the settings grid");
    if (assignment->getNumItems() != 0 || assignment->isEnabled() ||
        assignment->getText() != tr("Unassigned"))
        return fail("an empty assignment was not identified");
    const auto pointer = [&](juce::Point<float> point) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys::leftButtonModifier,
            0, 0, 0, 0, 0, shape, shape, juce::Time(), point, juce::Time(), 1, false);
    };
    shape->mouseDown(pointer({10, 106}));
    shape->mouseDrag(pointer({shape->getWidth() * .44f, 22}));
    shape->mouseDrag(pointer({shape->getWidth() * .85f, 96}));
    period->setSelectedId(4, juce::sendNotificationSync);
    target->setSelectedItemIndex(1, juce::sendNotificationSync);
    if (!click("Add target")) return fail("Add target had no clickable bounds");
    depth->setValue(38, juce::sendNotificationSync);
    const auto depthImage = depth->createComponentSnapshot(depth->getLocalBounds());
    if (!depthImage.isValid() || depthImage.getPixelAt(0, depthImage.getHeight() / 2).isTransparent())
        return fail("the rendered depth rail did not reach the field column");
    if (session.revision() != revision || session.arrangement().hostModulation || assignment->getNumItems() != 1)
        return fail("draft editing mutated the project");

    const auto directory = juce::SystemStats::getEnvironmentVariable("UDAW_HOST_MODULATION_SCREENSHOTS", {});
    const auto capture = [&](const char* filename) {
        if (directory.isEmpty()) return true;
        if (!juce::File::isAbsolutePath(directory)) return false;
        const juce::File folder(directory);
        const auto file = folder.getChildFile(filename);
        if (folder.createDirectory().failed() || (file.existsAsFile() && !file.deleteFile())) return false;
        auto stream = file.createOutputStream();
        return stream && juce::PNGImageFormat().writeImageToStream(current->createComponentSnapshot(current->getLocalBounds()), *stream);
    };
    if (!capture("HostModulation-Shape.png")) return fail("could not capture the drawn modulation");
    const auto savedTarget = target->getText(), savedAssignment = assignment->getText();
    source->setSelectedId(3, juce::sendNotificationSync);
    if (target->getText() != savedTarget || assignment->getText() != savedAssignment)
        return fail("switching to follower reset the candidate or the assignment");
    auto* follower = findSettingsControl<juce::ComboBox>(*current, tr("Follower channel"));
    auto* attack = findSettingsControl<juce::Slider>(*current, tr("Attack (ms)"));
    auto* release = findSettingsControl<juce::Slider>(*current, tr("Release (ms)"));
    auto* add = findSettingsControl<juce::TextButton>(*current, tr("Add target"));
    auto* remove = findSettingsControl<juce::TextButton>(*current, tr("Remove target"));
    auto* bypass = findSettingsControl<juce::ToggleButton>(*current, tr("Bypass source"));
    if (!bypass || bypass->getX() != target->getX() || bypass->getHeight() != SettingsPanel::rowHeight)
        return fail("the follower checkbox did not align to the field column");
    if (!follower || !attack || !release || !add || !remove || !follower->isShowing() || shape->isVisible() ||
        follower->getHeight() != SettingsPanel::rowHeight || release->getHeight() != SettingsPanel::rowHeight ||
        add->getHeight() != SettingsPanel::rowHeight || remove->getHeight() != SettingsPanel::rowHeight ||
        !depth->getParentComponent()->getLocalBounds().contains(depth->getBounds())) return fail("envelope follower rows were clipped");
    if (target->getY() != add->getY() || assignment->getY() != remove->getY() ||
        add->getX() - target->getRight() != SettingsPanel::padding ||
        remove->getX() - assignment->getRight() != SettingsPanel::padding ||
        add->getRight() != depth->getRight() || remove->getRight() != depth->getRight())
        return fail("target and assignment actions are not aligned with their fields");
    attack->setValue(32, juce::sendNotificationSync);
    release->setValue(260, juce::sendNotificationSync);
    if (!checkShortDialog(*current, "Host Modulation")) return fail("short display keyboard workflow");
    if (!capture("HostModulation-Follower.png")) return fail("could not capture envelope follower controls");
    if (directory.isNotEmpty()) std::fprintf(stderr, "Host Modulation client %d x %d, target row %d px, footer gap %d px\n",
        current->getWidth(), current->getHeight(), add->getHeight(), apply->getX() - cancel->getRight());
    target->setSelectedItemIndex(0, juce::sendNotificationSync);
    source->setSelectedId(1, juce::sendNotificationSync);
    if (target->getSelectedItemIndex() != 0 || assignment->getText() != savedAssignment)
        return fail("changing the candidate rewrote the assignment");
    if (!click("Apply")) return fail("could not apply the draft");
    const auto graph = session.arrangement().hostModulation;
    if (!graph || graph->sources.size() != 1 || graph->sources[0].assignments.size() != 1 ||
        std::abs(graph->sources[0].assignments[0].depth - .38f) > .0001f ||
        graph->sources[0].period != 3 || graph->sources[0].curve.front() > .25f ||
        !session.undo() || session.arrangement().hostModulation || !session.redo() || session.arrangement().hostModulation != graph)
        return fail("applied settings did not persist through undo/redo");
    runCommand(trackHostModulation);
    if (!view() || !click("Remove source") || !click("Cancel") || session.arrangement().hostModulation != graph)
        return fail("cancel replaced the saved graph");
    return true;
}
}
