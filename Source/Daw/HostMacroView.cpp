#include "HostMacroView.h"
#include "SettingsSliderRail.h"

namespace studio
{
namespace
{
juce::String nameFor(const HostMacro& macro, int slot)
{
    return macro.name.isNotEmpty() ? macro.name : trf("Macro {0}", {juce::String(slot + 1)});
}
}

HostMacroView::HostMacroView(juce::String channelName, bool canLearn)
    : SoundToolView("Host Macros", "Control several mixer and device parameters together.", TrackBadge::sample,
                    "Macro bank", "Close"), trackName(std::move(channelName)), midiAvailable(canLearn)
{
    for (auto* section : {&bankSection, &mappingSection, &midiSection})
    {
        section->setInterceptsMouseClicks(false, false);
        panelContent.addChildComponent(*section);
    }
    page.layout = [this](juce::Rectangle<int> bounds) {
        if (!mapping) frame.setBounds(bounds);
        layoutSettingsScroll(viewport, panelContent, mapping ? bounds : frame.contentBounds(), minimumRowsHeight);
        layoutPanel(withScrollGutter(panelContent.getLocalBounds()));
    };
    cancel.setVisible(false);
    cancel.onClick = [this] { exitMapping(); close(); };
    addRow(trackLabel, trackValue, "Channel");
    setUiTitle(trackValue, "Macro bank channel");
    trackValue.setText(trackName, juce::dontSendNotification);
    trackValue.setColour(juce::Label::textColourId, text);
    trackValue.setBorderSize({});
    addRow(macroLabel, macro, "Macro");
    addRow(valueLabel, value, "Value (%)");
    addRow(nameLabel, name, "Name");
    addRow(channelLabel, channel, "Target channel");
    addRow(targetLabel, target, "Target control");
    addRow(assignmentLabel, assignment, "Assignment");
    addRow(lowLabel, low, "Range start (%)");
    addRow(highLabel, high, "Range end (%)");
    addRow(curveLabel, curve, "Curve");
    for (auto* choice : {&macro, &channel, &target, &assignment, &curve}) SettingsPanel::styleChoice(*choice, choice->getTitle());
    for (auto* choice : {&channel, &target, &assignment})
        choice->setTextWhenNothingSelected(tr("Unassigned"));
    for (auto* slider : {&value, &low, &high})
    {
        configureSlider(*slider, 0, 100, 1, slider == &high ? 100 : 0);
        alignSettingsSliderRail(*slider);
    }
    value.setTextValueSuffix(" %");
    for (size_t i = 0; i < liveValues.size(); ++i)
    {
        auto& slider = liveValues[i];
        addRow(liveLabels[i], slider, "Macro value");
        configureSlider(slider, 0, 100, 1, 0);
        alignSettingsSliderRail(slider);
        slider.setTextValueSuffix(" %");
        slider.onDragStart = [this] { dragging = true; checkpointed = false; };
        slider.onDragEnd = [this] { dragging = false; };
        slider.onValueChange = [this, i] { changeValue(i); };
    }
    low.setTextValueSuffix(" %");
    high.setTextValueSuffix(" %");
    configureChoice(curve, std::array{"Linear", "Smooth", "Exponential"}, 0);
    name.setInputRestrictions(48);
    setUiCaption(bypass, "Bypass macro");
    setUiTitle(bypass, "Bypass macro");
    setUiCaption(reverse, "Reverse direction");
    setUiTitle(reverse, "Reverse direction");
    addRow(midiLabel, midiBinding, "MIDI assignment");
    SettingsPanel::styleLabel(midiBinding, {});
    midiBinding.setBorderSize({});
    for (auto* option : {&bypass, &reverse}) panelContent.addAndMakeVisible(*option);
    for (auto* button : {&edit, &add, &remove, &midi, &clearMidi, &discard})
    {
        styleButton(*button);
        button->setWantsKeyboardFocus(true);
        setUiTitle(*button, button->getButtonText());
        panelContent.addAndMakeVisible(*button);
    }
    mappingRows = {&nameLabel, &name, &channelLabel, &channel, &targetLabel, &target, &assignmentLabel, &assignment,
        &lowLabel, &low, &highLabel, &high, &curveLabel, &curve, &midiLabel, &midiBinding, &bypass, &reverse, &add, &remove, &midi, &clearMidi, &discard};
    mappingRows.insert(mappingRows.end(), {&bankSection, &mappingSection, &midiSection});
    apply = [this] { return commit(); };
    edit.onClick = [this] { enterMapping(); };
    discard.onClick = [this] { exitMapping(); };
    macro.onChange = [this] {
        finishLearn();
        selectedMacro = std::max(0, macro.getSelectedId() - 1);
        assignment.setSelectedId(0, juce::dontSendNotification);
        refresh();
    };
    channel.onChange = [this] { refreshTargets(); };
    assignment.onChange = [this] { refresh(); };
    name.onTextChange = [this] { editedMacro().name = name.getText().trim(); };
    bypass.onClick = [this] {
        editedMacro().bypass = bypass.getToggleState();
    };
    add.onClick = [this] { addMapping(); };
    remove.onClick = [this] {
        if (auto* item = selectedMapping())
        {
            auto& list = editedMacro().assignments;
            list.erase(list.begin() + (item - list.data()));
            refresh();
        }
    };
    low.onValueChange = [this] {
        if (low.getValue() > high.getValue()) high.setValue(low.getValue(), juce::dontSendNotification);
        editMapping();
    };
    high.onValueChange = [this] {
        if (high.getValue() < low.getValue()) low.setValue(high.getValue(), juce::dontSendNotification);
        editMapping();
    };
    reverse.onClick = curve.onChange = [this] { editMapping(); };
    midi.onClick = [this] {
        if (waiting) finishLearn();
        else if (learn) { waiting = true; learn(true); }
        refresh();
    };
    clearMidi.onClick = [this] { finishLearn(); editedMacro().midi.reset(); refresh(); };
    resizeForMode();
    refresh();
    startTimerHz(5);
}

HostMacroView::~HostMacroView()
{
    stopTimer();
    finishLearn();
}

void HostMacroView::finishLearn()
{
    if (std::exchange(waiting, false) && learn) learn(false);
}

void HostMacroView::sync()
{
    if (!isShowing())
    {
        const auto* dialog = findParentComponentOfClass<juce::DialogWindow>();
        if (mapping && dialog && !dialog->isVisible()) exitMapping();
        else finishLearn();
        return;
    }
    if (!mapping && read && !dragging)
    {
        auto next = read();
        if (current != next) { current = std::move(next); refresh(); }
    }
}

void HostMacroView::timerCallback() { sync(); }

void HostMacroView::enterMapping()
{
    opening = read ? read() : current;
    draft = opening.value_or(HostMacroBank{});
    channels = targetChoices ? targetChoices() : std::vector<ChannelChoice>{};
    channel.clear(juce::dontSendNotification);
    for (size_t i = 0; i < channels.size(); ++i) channel.addItem(channels[i].name, static_cast<int>(i + 1));
    if (channels.empty()) channel.setText(tr("Unassigned"), juce::dontSendNotification);
    else channel.setSelectedId(1, juce::dontSendNotification);
    refreshTargets();
    mapping = true;
    cancel.setVisible(true);
    resizeForMode();
    setUiCaption(done, "Apply");
    setUiTitle(done, "Apply");
    setStatus("Edits apply together as one undo step.");
    refresh();
}

void HostMacroView::exitMapping()
{
    finishLearn();
    mapping = false;
    cancel.setVisible(false);
    if (read) current = read();
    resizeForMode();
    setUiCaption(done, "Close");
    setUiTitle(done, "Close");
    setStatus({});
    refresh();
}

bool HostMacroView::commit()
{
    if (!mapping) return true;
    if (!write || !write(opening, draft))
    {
        setStatus("The macro bank changed before this draft could be applied.");
        return false;
    }
    exitMapping();
    return false;
}

void HostMacroView::changeValue(size_t index)
{
    if (mapping) return;
    if (move && move(index, static_cast<float>(liveValues[index].getValue() / 100), !dragging || !checkpointed) && dragging)
        checkpointed = true;
}

void HostMacroView::resizeForMode()
{
    const auto frameChrome = SettingsPanel::titleHeight + 2 * SettingsPanel::padding;
    const auto rowsHeight = mapping
        ? SettingsPanel::heightForRows(5) + SettingsPanel::heightForRows(7) +
          SettingsPanel::heightForRows(2) + 2 * SettingsPanel::padding
        : SettingsPanel::heightForRows(static_cast<int>(liveValues.size()) + 2);
    const auto height = dialogChromeHeight + rowsHeight - frameChrome;
    frame.setVisible(!mapping);
    if (mapping) page.addAndMakeVisible(viewport);
    else frame.addAndMakeVisible(viewport);
    setPreferredContentSize(620, rowsHeight - frameChrome, mapping ? rowsHeight : rowsHeight - frameChrome);
    page.resized();
    if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
    {
        const auto scale = juce::Component::getApproximateScaleFactorForComponent(dialog);
        auto usable = (dialog->getParentMonitorArea() / scale).reduced(SettingsPanel::padding);
        if (auto* peer = dialog->getPeer()) usable = peer->getFrameSize().subtractedFrom(usable);
        dialog->setContentComponentSize(620, usable.getHeight() > 0 ? std::min(height, usable.getHeight()) : height);
        if (!usable.isEmpty()) dialog->setBounds(dialog->getBounds().constrainedWithin(usable));
    }
}

void HostMacroView::refreshTargets()
{
    target.clear(juce::dontSendNotification);
    const auto row = channel.getSelectedId() - 1;
    if (juce::isPositiveAndBelow(row, static_cast<int>(channels.size())))
    {
        const auto& items = channels[static_cast<size_t>(row)].targets;
        for (size_t i = 0; i < items.size(); ++i) target.addItem(items[i].label, static_cast<int>(i + 1));
    }
    if (target.getNumItems() > 0) target.setSelectedItemIndex(0, juce::dontSendNotification);
    else target.setText(tr("Unassigned"), juce::dontSendNotification);
}

void HostMacroView::acceptMidi(SurfaceKey key)
{
    if (!waiting || !mapping) return;
    editedMacro().midi = key;
    finishLearn();
    refresh();
}

HostMacroAssignment* HostMacroView::selectedMapping()
{
    auto& items = editedMacro().assignments;
    const auto index = assignment.getSelectedId() - 1;
    return juce::isPositiveAndBelow(index, static_cast<int>(items.size())) ? &items[static_cast<size_t>(index)] : nullptr;
}

void HostMacroView::addMapping()
{
    const auto row = channel.getSelectedId() - 1;
    if (!juce::isPositiveAndBelow(row, static_cast<int>(channels.size()))) return;
    const auto& items = channels[static_cast<size_t>(row)].targets;
    const auto index = target.getSelectedId() - 1;
    auto& item = editedMacro();
    if (!juce::isPositiveAndBelow(index, static_cast<int>(items.size())) || item.assignments.size() >= HostMacro::maxAssignments) return;
    const auto& choice = items[static_cast<size_t>(index)];
    if (std::any_of(item.assignments.begin(), item.assignments.end(), [&](const auto& old) {
            return sameHostMacroTarget(old.target, choice.id);
        })) { setStatus("This target is already assigned to the macro."); return; }
    item.assignments.push_back({choice.id, (channels[static_cast<size_t>(row)].name + " / " + choice.label).substring(0, 160),
        0, 1, item.value});
    refresh();
    assignment.setSelectedId(static_cast<int>(item.assignments.size()), juce::sendNotificationSync);
}

void HostMacroView::editMapping()
{
    auto* item = selectedMapping();
    if (!item) return;
    item->low = static_cast<float>(low.getValue() / 100);
    item->high = static_cast<float>(high.getValue() / 100);
    item->reverse = reverse.getToggleState();
    item->curve = static_cast<HostMacroCurve>(std::max(0, curve.getSelectedId() - 1));
}

void HostMacroView::refresh()
{
    const auto presentation = mapping ? draft : current.value_or(HostMacroBank{});
    macro.clear(juce::dontSendNotification);
    for (size_t i = 0; i < presentation.controls.size(); ++i)
        macro.addItem(nameFor(presentation.controls[i], static_cast<int>(i)), static_cast<int>(i) + 1);
    macro.setSelectedId(selectedMacro + 1, juce::dontSendNotification);
    const auto& chosen = presentation.controls[static_cast<size_t>(selectedMacro)];
    value.setValue(chosen.value * 100, juce::dontSendNotification);
    value.setEnabled(false);
    for (auto* field : std::array<juce::Component*, 4>{&macro, &macroLabel, &value, &valueLabel}) field->setVisible(mapping);
    for (size_t i = 0; i < liveValues.size(); ++i)
    {
        auto& slider = liveValues[i];
        auto& label = liveLabels[i];
        const auto caption = nameFor(presentation.controls[i], static_cast<int>(i));
        label.setText(caption, juce::dontSendNotification);
        label.setVisible(!mapping);
        slider.setTitle(caption);
        slider.setValue(presentation.controls[i].value * 100, juce::dontSendNotification);
        slider.setEnabled(current.has_value());
        slider.setVisible(!mapping);
    }
    edit.setVisible(!mapping);
    for (auto* field : mappingRows) field->setVisible(mapping);
    if (mapping)
    {
        name.setText(chosen.name, juce::dontSendNotification);
        bypass.setToggleState(chosen.bypass, juce::dontSendNotification);
        midiBinding.setText(waiting ? tr("Move a controller on MIDI Control input") : chosen.midi ? chosen.midi->description() : tr("No MIDI binding"),
                          juce::dontSendNotification);
        midi.setEnabled(midiAvailable);
        setUiCaption(midi, waiting ? "Stop Learn" : "MIDI Learn");
        setUiTitle(midi, waiting ? "Stop Learn" : "MIDI Learn");
        clearMidi.setEnabled(chosen.midi.has_value());
        add.setEnabled(chosen.assignments.size() < HostMacro::maxAssignments && target.getNumItems() > 0);
        const auto old = assignment.getSelectedId();
        assignment.clear(juce::dontSendNotification);
        for (size_t i = 0; i < chosen.assignments.size(); ++i)
        {
            const auto& item = chosen.assignments[i];
            const auto state = targetStatus ? targetStatus(item.target) : AutomationTargetStatus::available;
            assignment.addItem(item.name + (state == AutomationTargetStatus::available ? juce::String{} : " / " + tr("Suspended")),
                               static_cast<int>(i) + 1);
        }
        if (!chosen.assignments.empty()) assignment.setSelectedId(juce::jlimit(1, assignment.getNumItems(), old), juce::dontSendNotification);
        else assignment.setText(tr("Unassigned"), juce::dontSendNotification);
        assignment.setEnabled(assignment.getNumItems() > 0);
        const auto* item = selectedMapping();
        for (auto* field : std::array<juce::Component*, 5>{&low, &high, &reverse, &curve, &remove}) field->setEnabled(item != nullptr);
        low.setValue(item ? item->low * 100 : 0, juce::dontSendNotification);
        high.setValue(item ? item->high * 100 : 100, juce::dontSendNotification);
        reverse.setToggleState(item && item->reverse, juce::dontSendNotification);
        curve.setSelectedId(item ? static_cast<int>(item->curve) + 1 : 1, juce::dontSendNotification);
    }
    resized();
}

void HostMacroView::layoutPanel(juce::Rectangle<int> area)
{
    const auto buttonRow = [&](juce::TextButton& first, juce::TextButton* second = nullptr) {
        auto row = SettingsPanel::nextRow(area).withTrimmedLeft(SettingsPanel::labelWidth + SettingsPanel::padding);
        first.setBounds(row.removeFromLeft(148));
        if (second) second->setBounds(row.withTrimmedLeft(SettingsPanel::padding).removeFromLeft(148));
    };
    if (!mapping)
    {
        placeRow(area, trackLabel, trackValue);
        for (size_t i = 0; i < liveValues.size(); ++i) placeRow(area, liveLabels[i], liveValues[i]);
        buttonRow(edit);
        return;
    }
    const auto section = [&](SettingsPanel& panel, int rows) {
        panel.setBounds(area.removeFromTop(SettingsPanel::heightForRows(rows)));
        area.removeFromTop(SettingsPanel::padding);
        return panel.contentBounds().translated(panel.getX(), panel.getY());
    };
    const auto fieldAction = [](juce::Rectangle<int> field, juce::TextButton& action) {
        action.setBounds(field.removeFromRight(134));
        return field.withTrimmedRight(SettingsPanel::padding);
    };
    auto bank = section(bankSection, 5);
    placeRow(bank, trackLabel, trackValue);
    placeRow(bank, macroLabel, macro);
    placeRow(bank, valueLabel, value);
    placeRow(bank, nameLabel, name);
    const auto left = SettingsPanel::labelWidth + SettingsPanel::padding;
    bypass.setBounds(fieldAction(SettingsPanel::nextRow(bank).withTrimmedLeft(left), discard));

    auto mappings = section(mappingSection, 7);
    placeRow(mappings, channelLabel, channel);
    target.setBounds(fieldAction(SettingsPanel::fieldBounds(SettingsPanel::nextRow(mappings), targetLabel), add));
    assignment.setBounds(fieldAction(SettingsPanel::fieldBounds(SettingsPanel::nextRow(mappings), assignmentLabel), remove));
    placeRow(mappings, lowLabel, low);
    placeRow(mappings, highLabel, high);
    placeRow(mappings, curveLabel, curve);
    reverse.setBounds(SettingsPanel::nextRow(mappings).withTrimmedLeft(left));

    area = section(midiSection, 2);
    placeRow(area, midiLabel, midiBinding);
    buttonRow(midi, &clearMidi);
}
}
