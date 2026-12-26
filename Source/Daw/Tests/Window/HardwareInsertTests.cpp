#include "../../Editor/Editor.h"
#include "../../HardwareInsertView.h"
#include "../Studio/StudioFixtures.h"
#include "FindSettingsControl.h"

namespace studio::app
{
bool Editor::testHardwareInsertDialog()
{
    runCommand(viewHardwareInsert);
    const auto normalEntry = hardwareInsertWindow && hardwareInsertWindow->isVisible() &&
        dynamic_cast<HardwareInsertView*>(hardwareInsertWindow->getContentComponent()) != nullptr;
    if (!normalEntry) return false;
    hardwareInsertWindow.reset();

    auto targetSession = std::make_unique<Session>();
    studio_tests::TestDevice device(48000, 8, 4, "Synthetic interface");
    targetSession->audioDeviceAboutToStart(&device);
    if (targetSession->addTrack({}, false, false, false, 0, false, false, "Hardware channel") != 0) return false;
    auto form = std::make_unique<HardwareInsertView>(*targetSession);
    auto& view = *form;
    std::unique_ptr<juce::DialogWindow> window(createSettingsDialog(std::move(form), *this, "Hardware insert"));
    window->setVisible(true);
    const auto rect = [&](const juce::Component& element) { return view.getLocalArea(&element, element.getLocalBounds()); };
    auto* target = findSettingsControl<juce::ComboBox>(view, "Hardware insert track");
    auto* send = findSettingsControl<juce::ComboBox>(view, "Hardware send pair");
    auto* returns = findSettingsControl<juce::ComboBox>(view, "Hardware return pair");
    auto* enable = findSettingsControl<juce::ToggleButton>(view, "Use hardware insert");
    auto* apply = findSettingsControl<juce::TextButton>(view, "Apply");
    auto* close = findSettingsControl<juce::TextButton>(view, "Close");
    auto* measure = findSettingsControl<juce::TextButton>(view, "Measure");
    auto* state = findSettingsControl<juce::Label>(view, "Hardware insert status");
    if (!target || !send || !returns || !enable || !apply || !close || !measure || !state) return false;
    const auto gutter = SettingsPanel::padding;
    if (view.getWidth() - rect(*target).getRight() != 2 * gutter ||
        rect(*apply).getY() - rect(*measure).getBottom() != 2 * gutter ||
        rect(*send).getY() - rect(*target).getBottom() != gutter ||
        rect(*returns).getY() - rect(*send).getBottom() != gutter || rect(*target).getHeight() != SettingsPanel::rowHeight ||
        rect(*apply).getX() - rect(*close).getRight() != gutter ||
        view.getWidth() - rect(*apply).getRight() != gutter || view.getHeight() - rect(*apply).getBottom() != gutter ||
        rect(*apply).getWidth() != settingsButtonWidth || rect(*apply).getHeight() != settingsFooterHeight ||
        rect(*close).getWidth() != settingsButtonWidth || rect(*close).getHeight() != settingsFooterHeight)
        return false;

    const auto select = [](juce::ComboBox& box, int item) {
        box.setSelectedId(box.getItemId(item), juce::dontSendNotification);
        box.onChange();
    };
    select(*target, 1);
    select(*send, send->getNumItems() - 1);
    select(*returns, returns->getNumItems() - 1);
    enable->setToggleState(true, juce::dontSendNotification);
    enable->onClick();
    if (!apply->isEnabled()) return false;
    apply->onClick();
    const auto saved = targetSession->hardwareInsertSnapshot();
    if (!saved.settings.enabled || saved.settings.send != 6 || saved.settings.input != 2 ||
        !measure->isEnabled() || !state->getText().contains("Unverified"))
        return false;
    const auto path = juce::SystemStats::getEnvironmentVariable("UDAW_HARDWARE_INSERT_SCREENSHOTS", {});
    const auto capture = [&](const char* name) {
        if (!juce::File::isAbsolutePath(path)) return true;
        const auto file = juce::File(path).getChildFile(name);
        if (file.getParentDirectory().createDirectory().failed()) return false;
        auto stream = file.createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed()) return false;
        return juce::PNGImageFormat().writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), *stream);
    };
    if (!capture("hardware-insert-unverified.png")) return false;
    targetSession->audioDeviceStopped();
    view.refresh();
    return !measure->isEnabled() && state->getText().contains("unavailable") && capture("hardware-insert-missing.png");
}
}
