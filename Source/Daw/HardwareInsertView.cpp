#include "HardwareInsertView.h"

namespace studio
{
namespace
{
juce::String pairName(int first)
{
    return juce::String(first + 1) + " / " + juce::String(first + 2);
}

juce::String statusText(const HardwareInsertSnapshot& view)
{
    switch (view.status)
    {
        case HardwareStatus::unset: return tr("Choose a track and stereo pairs, then Apply.");
        case HardwareStatus::missing:
            if (view.fault == HardwareFault::occupied) return tr("Bypassed: send or return is already in use.");
            if (view.fault == HardwareFault::capture) return tr("Bypassed: stop recording, monitoring, loops and scenes.");
            if (view.fault == HardwareFault::project) return tr("Bypassed: choose an unlocked and audible audio track.");
            return tr("Bypassed: device, rate or stereo route unavailable.");
        case HardwareStatus::unverified: return tr("Unverified: measure at the current sample rate and buffer.");
        case HardwareStatus::ready: return view.settings.enabled ? tr("Verified. Arm to use during playback.") :
                                                                   tr("Bypassed. Enable the insert and Apply to arm.");
        case HardwareStatus::armed: return tr("Armed. Playback will use the hardware.");
        case HardwareStatus::calibrating: return tr("Measuring the stereo round trip...");
        case HardwareStatus::printing: return tr("Printing the selected range in real time...");
        case HardwareStatus::printReady: return tr("Print ready. Add it as an editable audio track.");
        case HardwareStatus::fault:
            if (view.fault == HardwareFault::signal) return tr("Bypassed: no clean stereo return.");
            if (view.fault == HardwareFault::callback) return tr("Bypassed: an audio callback was interrupted.");
            return tr("Bypassed. Recheck the route before arming.");
    }
    return {};
}
}

HardwareInsertView::HardwareInsertView(Session& owner) : engine(owner)
{
    using Grid = SettingsPanel;
    const auto project = engine.arrangement();
    openingRevision = project.revision;
    target.addItem(tr("None"), 1);
    for (const auto& track : project.tracks)
        if (!track.isMidi && !track.isGroup)
        {
            tracks.push_back(track.id);
            target.addItem(track.name, static_cast<int>(tracks.size()) + 1);
        }
    Grid::styleLabel(targetLabel, "Audio track");
    Grid::styleLabel(sendLabel, "Send output pair");
    Grid::styleLabel(returnLabel, "Return input pair");
    Grid::styleChoice(target, "Hardware insert track");
    Grid::styleChoice(send, "Hardware send pair");
    Grid::styleChoice(returns, "Hardware return pair");
    setUiTitle(enable, enable.getButtonText());
    Grid::styleLabel(hardwareDevice, {});
    hardwareDevice.setColour(juce::Label::textColourId, secondary);
    for (auto* control : std::array<juce::Component*, 8>{
            &targetLabel, &sendLabel, &returnLabel, &target, &send, &returns, &enable, &hardwareDevice})
        setup.addAndMakeVisible(*control);
    Grid::styleLabel(state, {});
    setUiTitle(state, "Hardware insert status");
    Grid::styleLabel(hint, "Measure sends a quiet stereo test. Use spare line-level pairs.");
    hint.setColour(juce::Label::textColourId, secondary);
    operation.addAndMakeVisible(state);
    operation.addAndMakeVisible(hint);
    for (auto* button : {&calibrate, &arm, &print, &place, &close, &apply})
    {
        styleButton(*button);
        setUiTitle(*button, button->getButtonText());
    }
    setUiTooltip(calibrate, "Measure the hardware delay with a test signal below -36 dBFS");
    for (auto* button : {&calibrate, &arm, &print, &place}) operation.addAndMakeVisible(*button);
    for (auto* button : {&close, &apply}) addAndMakeVisible(*button);
    apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
    Grid::styleLabel(message, {});
    addAndMakeVisible(message);
    page.addAndMakeVisible(setup);
    page.addAndMakeVisible(operation);
    addAndMakeVisible(page);
    page.layout = [this](juce::Rectangle<int> area) {
        setup.setBounds(area.removeFromTop(Grid::heightForRows(5)));
        auto routing = setup.contentBounds();
        target.setBounds(Grid::fieldBounds(Grid::nextRow(routing), targetLabel));
        send.setBounds(Grid::fieldBounds(Grid::nextRow(routing), sendLabel));
        returns.setBounds(Grid::fieldBounds(Grid::nextRow(routing), returnLabel));
        enable.setBounds(Grid::nextRow(routing).withTrimmedLeft(Grid::labelWidth + Grid::padding));
        hardwareDevice.setBounds(Grid::nextRow(routing));
        area.removeFromTop(Grid::padding);
        operation.setBounds(area.removeFromTop(Grid::heightForRows(3)));
        auto rows = operation.contentBounds();
        state.setBounds(Grid::nextRow(rows));
        hint.setBounds(Grid::nextRow(rows));
        auto buttons = Grid::nextRow(rows);
        calibrate.setBounds(Grid::nextColumn(buttons, 4));
        arm.setBounds(Grid::nextColumn(buttons, 3));
        print.setBounds(Grid::nextColumn(buttons, 2));
        place.setBounds(buttons);
    };
    const auto changed = [this] { editing = true; refresh(); };
    target.onChange = send.onChange = returns.onChange = changed;
    enable.onClick = changed;
    calibrate.onClick = [this] { showResult(engine.startHardwareCalibration()); };
    arm.onClick = [this] {
        if (latest.status == HardwareStatus::armed || latest.status == HardwareStatus::calibrating ||
            latest.status == HardwareStatus::printing || latest.status == HardwareStatus::printReady)
        {
            engine.cancelHardwareInsert();
            showResult({});
        }
        else showResult(engine.armHardwareInsert());
    };
    print.onClick = [this] { showResult(engine.startHardwarePrint(range ? range() : TimeRange{})); };
    place.onClick = [this] {
        int index = -1;
        auto result = engine.finishHardwarePrint(index);
        if (result.isEmpty() && applied) applied(index);
        showResult(std::move(result));
    };
    apply.onClick = [this] { applySettings(); };
    close.onClick = [this] {
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->setVisible(false);
    };
    setSize(660, SettingsPage::headerHeight + Grid::heightForRows(5) +
                  Grid::heightForRows(3) + 4 * Grid::padding + settingsFooterHeight);
    refresh();
    startTimer(200);
}

void HardwareInsertView::resized()
{
    auto bounds = getLocalBounds().withTrimmedBottom(SettingsPanel::padding);
    auto footer = bounds.removeFromBottom(settingsFooterHeight).reduced(SettingsPanel::padding, 0);
    message.setBounds(layoutSettingsFooter(footer, close, apply));
    page.setBounds(bounds);
}

void HardwareInsertView::refreshPair(juce::ComboBox& choice, std::span<const int> pairs, int saved)
{
    choice.clear(juce::dontSendNotification);
    for (const int pair : pairs) choice.addItem(pairName(pair), pair + 1);
    if (saved >= 0 && std::find(pairs.begin(), pairs.end(), saved) == pairs.end())
        choice.addItem(pairName(saved) + " (" + tr("Unavailable") + ")", saved + 1);
    choice.setSelectedId(saved + 1, juce::dontSendNotification);
}

void HardwareInsertView::refresh()
{
    auto now = engine.hardwareInsertSnapshot();
    if (!editing)
    {
        openingRevision = engine.revision();
        const auto found = std::find(tracks.begin(), tracks.end(), now.settings.track);
        target.setSelectedId(found == tracks.end() ? 1 : static_cast<int>(found - tracks.begin()) + 2, juce::dontSendNotification);
        if (send.getNumItems() == 0 || now.outputs != latest.outputs || now.settings.send != latest.settings.send)
            refreshPair(send, now.outputs, now.settings.send);
        if (returns.getNumItems() == 0 || now.inputs != latest.inputs || now.settings.input != latest.settings.input)
            refreshPair(returns, now.inputs, now.settings.input);
        send.setSelectedId(now.settings.send + 1, juce::dontSendNotification);
        returns.setSelectedId(now.settings.input + 1, juce::dontSendNotification);
        enable.setToggleState(now.settings.enabled, juce::dontSendNotification);
    }
    const auto summary = now.device.isEmpty() ? tr("No active full-duplex playback device.") :
        now.device.replace("\n", " / ") + "  " + juce::String(now.rate) + " Hz / " +
            juce::String(now.buffer) + " " + tr("sample buffer");
    hardwareDevice.setText(summary, juce::dontSendNotification);
    hardwareDevice.setTooltip(summary);
    const bool busy = now.status == HardwareStatus::calibrating || now.status == HardwareStatus::printing;
    const bool verified = now.latency > 0 && now.status != HardwareStatus::missing;
    const auto armed = now.status == HardwareStatus::armed;
    apply.setEnabled(editing && !busy);
    calibrate.setEnabled(!editing && !busy && now.status != HardwareStatus::missing && now.status != HardwareStatus::unset);
    arm.setButtonText(tr(busy || now.status == HardwareStatus::printReady ? "Cancel" : armed ? "Disarm" : "Arm"));
    setUiTitle(arm, arm.getButtonText());
    arm.setEnabled(busy || now.status == HardwareStatus::printReady || armed || (!editing && verified && now.settings.enabled));
    print.setEnabled(armed && !editing);
    place.setEnabled(now.status == HardwareStatus::printReady);
    auto text = statusText(now);
    if (now.latency > 0 && now.rate > 0)
        text += "  " + juce::String(now.latency) + " " + tr("samples") + " (" +
            juce::String(1000.0 * now.latency / now.rate, 2) + " ms)";
    state.setText(text, juce::dontSendNotification);
    latest = std::move(now);
}

void HardwareInsertView::showResult(juce::String result)
{
    message.setText(std::move(result), juce::dontSendNotification);
    refresh();
}

void HardwareInsertView::applySettings()
{
    HardwareInsertSettings pending;
    const auto index = target.getSelectedId() - 2;
    if (juce::isPositiveAndBelow(index, static_cast<int>(tracks.size())))
    {
        pending.track = tracks[static_cast<size_t>(index)];
        pending.send = send.getSelectedId() - 1;
        pending.input = returns.getSelectedId() - 1;
        pending.device = !latest.settings.track.isNull() && pending.send == latest.settings.send &&
                         pending.input == latest.settings.input && !enable.getToggleState()
            ? latest.settings.device : latest.device;
        pending.enabled = enable.getToggleState();
    }
    auto result = engine.setHardwareInsert(std::move(pending), openingRevision);
    if (result.isEmpty())
    {
        editing = false;
        if (applied) applied(-1);
    }
    showResult(std::move(result));
}

void HardwareInsertView::timerCallback()
{
    if (!isShowing()) return;
    if (latest.status == HardwareStatus::calibrating)
    {
        const auto result = engine.finishHardwareCalibration();
        if (result.isNotEmpty()) message.setText(result, juce::dontSendNotification);
        else if (engine.revision() != openingRevision && applied) applied(-1);
    }
    refresh();
}
}
