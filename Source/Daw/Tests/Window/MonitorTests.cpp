#include "../../Editor/Editor.h"
#include "../../CueMixView.h"
#include "../Studio/StudioFixtures.h"
#include "FindSettingsControl.h"
#include "DispatchWindowMessages.h"

namespace studio::app
{
bool Editor::testMonitorDialog()
{
    runCommand(viewCueMixes);
    auto* opened = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
    if (!opened) return false;
    const auto normalEntry = dynamic_cast<CueMixView*>(opened->getContentComponent()) != nullptr;
    const juce::Component::SafePointer<juce::DialogWindow> normalWindow(opened);
    opened->exitModalState(0);
    if (!normalEntry || !dispatchWindowMessagesUntil([&] { return !normalWindow; })) return false;

    auto fixture = std::make_unique<Session>();
    studio_tests::TestDevice device(studio_tests::testRate, 8, 1, "Synthetic interface");
    fixture->audioDeviceAboutToStart(&device);
    const auto first = fixture->addTrack({}, false, false, false, 0, false, false, "Vocal");
    const auto second = fixture->addTrack({}, false, false, false, 0, false, false, "Guitar");
    if (first < 0 || second < 0) return false;
    auto project = fixture->arrangement();
    project.tracks.front().cueSends[0].level = 0.4f;
    if (!fixture->setCueMixes(project.tracks, {0.8f, 1.f}, project.revision)) return false;
    project = fixture->arrangement();
    const auto title = "Monitor and cue mixes";
    auto form = std::make_unique<CueMixView>(project, std::array<juce::String, CueSend::pairCount>{"Out 3 / Out 4", "Out 5 / Out 6"});
    auto& view = *form;
    bool usedReference = false;
    view.monitor.read = [&] {
        auto viewState = fixture->monitorSnapshot();
        viewState.reference = !viewState.fallback && usedReference;
        return viewState;
    };
    view.monitor.channelNames = [] {
        juce::StringArray names;
        for (int channel = 1; channel <= 8; ++channel) names.add("Out " + juce::String(channel));
        return names;
    };
    view.monitor.selectOutput = [&](MonitorDestinationChoice choice) { fixture->setMonitorDestination(std::move(choice)); };
    view.monitor.setControls = [&](MonitorControls controls) { fixture->setMonitorControls(controls); };
    view.monitor.selectReference = [&](bool reference) { usedReference = reference; };
    view.onApply = [&](std::span<const Track> tracks, CueMasters masters) {
        return fixture->setCueMixes(tracks, masters, project.revision);
    };
    view.monitor.refresh();
    auto* dialog = launchSettingsDialog(std::move(form), *this, title);
    const juce::Component::SafePointer<juce::DialogWindow> window(dialog);
    const juce::ScopeGuard dismiss{[window] { if (auto* active = window.getComponent()) active->exitModalState(0); }};

    const auto rect = [&](const juce::Component& element) { return view.getLocalArea(&element, element.getLocalBounds()); };
    auto* tabs = findSettingsControl<juce::TabbedComponent>(view);
    auto* output = findSettingsControl<juce::ComboBox>(view.monitor.page, "Monitor output pair");
    auto* source = findSettingsControl<juce::ComboBox>(view.monitor.page, "Monitor source");
    auto* mute = findSettingsControl<juce::ToggleButton>(view.monitor.page, "Mute");
    auto* dim = findSettingsControl<juce::ToggleButton>(view.monitor.page, "Dim (-20 dB)");
    auto* mono = findSettingsControl<juce::ToggleButton>(view.monitor.page, "Mono");
    auto* status = findSettingsControl<juce::Label>(view.monitor.page, "Monitor route status");
    auto* apply = findSettingsControl<juce::TextButton>(view, "Apply");
    auto* cancel = findSettingsControl<juce::TextButton>(view, "Cancel");
    if (!tabs || !output || !source || !mute || !dim || !mono || !status || !apply || !cancel) return false;
    const auto footer = [&](const juce::TextButton& button) {
        return rect(button).getWidth() == settingsButtonWidth && rect(button).getHeight() == settingsFooterHeight &&
               view.getHeight() - rect(button).getBottom() == SettingsPanel::padding && view.getLocalBounds().contains(rect(button));
    };
    if (!footer(*apply) || !footer(*cancel) || view.getWidth() - rect(*apply).getRight() != SettingsPanel::padding ||
        rect(*apply).getX() - rect(*cancel).getRight() != SettingsPanel::padding ||
        rect(*cancel).getY() - rect(*tabs).getBottom() != SettingsPanel::padding ||
        rect(*tabs).getX() != SettingsPanel::padding || rect(*tabs).getY() != SettingsPanel::padding)
        return false;
    for (const auto* row : std::array<juce::Component*, 5>{source, output, mute, dim, mono})
        if (!row->isShowing() || row->getHeight() != SettingsPanel::rowHeight || !rect(*tabs).contains(rect(*row)))
            return false;

    const auto gap = SettingsPanel::padding;
    if (rect(*output).getY() - rect(*source).getBottom() != gap || rect(*mute).getY() - rect(*output).getBottom() != gap ||
        rect(*dim).getX() - rect(*mute).getRight() != gap || rect(*mono).getX() - rect(*dim).getRight() != gap ||
        rect(*status).getY() - rect(*mono).getBottom() != gap || output->getNumItems() != 4)
        return false;
    source->setSelectedId(2, juce::dontSendNotification);
    source->onChange();
    if (!usedReference) return false;
    output->setSelectedId(output->getItemId(output->getNumItems() - 1), juce::dontSendNotification);
    output->onChange();
    dim->setToggleState(true, juce::dontSendNotification);
    dim->onClick();
    mono->setToggleState(true, juce::dontSendNotification);
    mono->onClick();
    if (fixture->monitorSnapshot().effectivePair != 6 || !fixture->monitorSnapshot().controls.dim ||
        !fixture->monitorSnapshot().controls.mono || !status->getText().contains("7 / 8"))
        return false;

    const auto folderName = juce::SystemStats::getEnvironmentVariable("UDAW_MONITOR_SCREENSHOTS", {});
    const auto capture = [&](const char* name) {
        if (!juce::File::isAbsolutePath(folderName)) return true;
        const auto file = juce::File(folderName).getChildFile(name);
        if (file.getParentDirectory().createDirectory().failed()) return false;
        auto stream = file.createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed()) return false;
        return juce::PNGImageFormat().writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), *stream);
    };
    if (!capture("monitor.png")) return false;

    fixture->audioDeviceStopped();
    studio_tests::TestDevice replacement(studio_tests::testRate, 2, 1, "Replacement output");
    fixture->audioDeviceAboutToStart(&replacement);
    view.monitor.refresh();
    if (!fixture->monitorSnapshot().fallback || !status->getText().contains("Selected pair unavailable") ||
        source->getSelectedId() != 1 || !capture("monitor-fallback.png"))
        return false;
    output->setSelectedId(1, juce::dontSendNotification);
    output->onChange();
    if (fixture->monitorSnapshot().fallback) return false;

    tabs->setCurrentTabIndex(1);
    auto* cuePage = tabs->getTabContentComponent(1);
    auto* cueMaster = cuePage ? findSettingsControl<juce::Slider>(*cuePage, "Cue master (%)") : nullptr;
    if (!cueMaster || !cueMaster->isShowing() || cueMaster->getValue() != 80.0) return false;
    cueMaster->setValue(65);
    if (!capture("cue-a.png")) return false;
    apply->onClick();
    return std::abs(fixture->arrangement().cueMasters[0] - 0.65f) < 1.0e-6f;
}
}
