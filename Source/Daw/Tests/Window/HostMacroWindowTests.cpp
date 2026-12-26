#include "../../Editor/Editor.h"
#include "../../HostMacroView.h"
#include "FindSettingsControl.h"
#include <cstdio>

#include "ShortDialogChecks.h"

namespace studio::app
{
bool Editor::testHostMacros()
{
    const auto fail = [](const char* detail) { std::fprintf(stderr, "Host Macros window: %s\n", detail); return false; };
    const auto previousSurface = appPreferences.surface;
    const auto cleanup = juce::ScopeGuard{[&] {
        hostMacroWindow.reset();
        appPreferences.surface = previousSurface;
        configureMidiSurface();
    }};
    const auto row = session.addTrack();
    if (row < 0) return fail("could not create bank track");
    const auto id = session.arrangement().tracks[static_cast<size_t>(row)].id;
    appPreferences.surface.input = "Host Macro test input";
    appPreferences.surface.bindings.clear();
    appPreferences.surface.mackie = false;
    configureMidiSurface();
    midiEdited();
    timeline.select(-1, row);
    runCommand(trackHostMacros);
    const auto form = [&] { return hostMacroWindow ? dynamic_cast<HostMacroView*>(hostMacroWindow->getContentComponent()) : nullptr; };
    auto* view = form();
    if (!view || !view->isShowing()) return fail("Track command did not open the bank");
    const auto press = [&](const char* title) {
        auto* view = form();
        if (!view) return false;
        auto* button = findSettingsControl<juce::TextButton>(*view, tr(title));
        if (!button || !button->isShowing() || !button->isEnabled() || !button->onClick) return false;
        if (button->getHeight() < SettingsPanel::rowHeight || button->getWidth() < 72) return false;
        button->onClick();
        return true;
    };
    if (!press("Edit mappings")) return fail("mapping mode could not be opened");
    auto* channelName = findSettingsControl<juce::Label>(*view, tr("Macro bank channel"));
    if (!channelName || !channelName->isShowing() || channelName->getText().isEmpty() ||
        channelName->getX() < SettingsPanel::labelWidth)
        return fail("channel name was missing from the value column");
    auto* cancel = findSettingsControl<juce::TextButton>(*view, tr("Cancel"));
    auto* apply = findSettingsControl<juce::TextButton>(*view, tr("Apply"));
    if (!cancel || !apply || !cancel->isShowing() || cancel->getHeight() != settingsFooterHeight ||
        cancel->getWidth() != settingsButtonWidth || cancel->getY() != apply->getY() ||
        apply->getX() - cancel->getRight() != SettingsPanel::padding)
        return fail("mapping footer did not provide Cancel and Apply on the settings grid");
    auto* target = findSettingsControl<juce::ComboBox>(*view, tr("Target control"));
    auto* name = findSettingsControl<juce::TextEditor>(*view, tr("Name"));
    auto* reverse = findSettingsControl<juce::ToggleButton>(*view, tr("Reverse direction"));
    auto* assignment = findSettingsControl<juce::ComboBox>(*view, tr("Assignment"));
    if (!target || !name || !reverse || !assignment || target->getNumItems() < 5) return fail("target or mapping controls unavailable");
    if (target->getHeight() != SettingsPanel::rowHeight || name->getBounds().getX() != target->getBounds().getX() ||
        target->getWidth() < 200 || assignment->getBounds().getX() != target->getBounds().getX())
        return fail("mapping fields did not follow the settings grid");
    const auto beside = [&](const char* action, const juce::Component& field) {
        const auto* button = findSettingsControl<juce::TextButton>(*view, tr(action));
        return button && button->getHeight() == SettingsPanel::rowHeight && button->getY() == field.getY() &&
               button->getX() - field.getRight() == SettingsPanel::padding;
    };
    if (!beside("Add target", *target) || !beside("Remove target", *assignment) ||
        !findSettingsControl<SettingsPanel>(*view, tr("Mappings")) ||
        !findSettingsControl<SettingsPanel>(*view, tr("MIDI")))
        return fail("bank, target mappings and MIDI actions were not grouped");
    if (assignment->getNumItems() != 0 || assignment->isEnabled() ||
        assignment->getText() != tr("Unassigned"))
        return fail("an empty assignment was not identified");
    target->setSelectedItemIndex(1, juce::sendNotificationSync);
    name->setText("Stereo Focus", false);
    name->onTextChange();
    if (!press("Add target") || !assignment->getText().contains("Pan") || !press("MIDI Learn"))
        return fail("could not draft pan and learn MIDI");
    reverse->setToggleState(true, juce::sendNotificationSync);
    const SurfaceKey cc{1, 74, false};
    if (!surfaceQueue.receive(appPreferences.surface.input, cc.message(95))) return fail("learn input did not reach the control queue");
    processSurfaceEvents();
    auto* binding = findSettingsControl<juce::Label>(*view, tr("MIDI assignment"));
    if (!binding || !binding->getText().contains("74") || session.hostMacroBank(id))
        return fail("learn was not displayed or mutated the opening bank");
    auto* range = findSettingsControl<juce::Slider>(*view, tr("Range start (%)"));
    if (!range || range->getX() != target->getX()) return fail("the range slider did not align to the target field");
    const auto rangeImage = range->createComponentSnapshot(range->getLocalBounds());
    if (!rangeImage.isValid() || rangeImage.getPixelAt(0, rangeImage.getHeight() / 2).isTransparent())
        return fail("the rendered range rail did not reach the field column");
    const auto shot = [&](const char* filename) {
        const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_HOST_MACRO_SCREENSHOTS", {});
        if (path.isEmpty()) return true;
        if (!juce::File::isAbsolutePath(path)) return false;
        const juce::File output(path);
        if (output.createDirectory().failed()) return false;
        const auto file = output.getChildFile(filename);
        if (file.existsAsFile() && !file.deleteFile()) return false;
        auto stream = file.createOutputStream();
        return stream && juce::PNGImageFormat().writeImageToStream(view->createComponentSnapshot(view->getLocalBounds()), *stream);
    };
    if (!checkShortDialog(*view, "Host Macros")) return fail("short display keyboard workflow");
    if (!shot("HostMacros-Mapping.png") || !press("Apply")) return fail("mapping could not be captured or applied");
    const auto bank = session.hostMacroBank(id);
    if (!bank || bank->controls[0].name != "Stereo Focus" || bank->controls[0].midi != cc ||
        bank->controls[0].assignments.size() != 1 || !bank->controls[0].assignments[0].reverse)
        return fail("applied draft did not become the project bank");
    if (!surfaceQueue.receive(appPreferences.surface.input, cc.message(127))) return fail("learned controller did not reach live macro");
    processSurfaceEvents();
    view->sync();
    const auto* live = findSettingsControl<juce::Slider>(*view, "Stereo Focus");
    if (!live || !live->isShowing() || live->getValue() != 100 || session.hostMacroBank(id)->controls[0].value != 1 ||
        !shot("HostMacros-Bank.png") || !session.undo() || session.hostMacroBank(id)->controls[0].value != .5f ||
        !session.redo() || session.hostMacroBank(id)->controls[0].value != 1) return fail("bank undo/redo or live capture failed");

    if (!press("Edit mappings") || !press("Remove target") || !press("Discard draft") ||
        session.hostMacroBank(id)->controls[0].assignments.size() != 1 || !view->isShowing() ||
        cancel->isShowing()) return fail("discard did not return to the committed live bank");

    const auto committed = session.hostMacroBank(id);
    const auto draftRemoval = [&] { return press("Edit mappings") && press("Remove target"); };
    if (!draftRemoval() || !press("MIDI Learn") || !press("Cancel") || view->isShowing() || view->learning() ||
        session.hostMacroBank(id) != committed)
        return fail("Cancel did not close without committing the draft or leave MIDI Learn inactive");

    runCommand(trackHostMacros);
    if (!draftRemoval() || !static_cast<juce::Component&>(*hostMacroWindow).keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) ||
        form()->isShowing() || session.hostMacroBank(id) != committed)
        return fail("Escape did not close without committing the draft");

    runCommand(trackHostMacros);
    if (!draftRemoval()) return fail("could not prepare a draft for window close");
    hostMacroWindow->closeButtonPressed();
    if (form()->isShowing() || session.hostMacroBank(id) != committed)
        return fail("window close committed a draft");
    return true;
}
}
