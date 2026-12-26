#include "HostModulationView.h"
#include "HostMacros.h"
#include "SettingsSliderRail.h"

namespace studio
{
namespace
{
void defaultShape(HostModulationSource& source)
{
    for (size_t i = 0; i < source.curve.size(); ++i)
    {
        const auto phase = static_cast<float>(i) / (source.curve.size() - 1);
        source.curve[i] = source.kind == HostModulationKind::lfo ?
            .5f + .5f * std::sin(juce::MathConstants<float>::twoPi * static_cast<float>(i) / source.curve.size()) :
            1.f - std::abs(2.f * phase - 1.f);
    }
}
}

HostModulationView::HostModulationView(HostModulationGraph graph, std::vector<Channel> catalog)
    : SoundToolView("Host Modulation", "Map a drawn curve or the channel's input level to mixer and device controls.",
                    TrackBadge::sample, "Sources and targets"), draft(std::move(graph)), channels(std::move(catalog))
{
    addRow(sourceLabel, source, "Modulation source");
    addRow(nameLabel, name, "Source name");
    addRow(kindLabel, kind, "Source type");
    addRow(periodLabel, period, "Period (quarter notes)");
    addRow(triggerLabel, trigger, "Phase reset");
    addRow(followerLabel, follower, "Follower channel");
    addRow(attackLabel, attack, "Attack (ms)");
    addRow(releaseLabel, release, "Release (ms)");
    addRow(ownerLabel, owner, "Target channel");
    addRow(targetLabel, target, "Target control");
    addRow(targetsLabel, targets, "Assignment");
    addRow(depthLabel, depth, "Depth (%)");
    for (auto* choice : {&source, &kind, &period, &trigger, &follower, &owner, &target, &targets})
        SettingsPanel::styleChoice(*choice, choice->getTitle());
    for (auto* choice : {&source, &owner, &target, &targets})
        choice->setTextWhenNothingSelected(tr("Unassigned"));
    configureChoice(kind, std::array{"LFO (loop)", "Envelope (one shot)", "Envelope follower"}, 0);
    configureChoice(trigger, std::array{"Project start", "Override section start"}, 0);
    for (size_t i = 0; i < hostModulationPeriods.size(); ++i)
        period.addItem(juce::String(hostModulationPeriods[i]), static_cast<int>(i) + 1);
    for (size_t i = 0; i < channels.size(); ++i)
        owner.addItem(channels[i].name, static_cast<int>(i + 1));
    if (owner.getNumItems()) owner.setSelectedId(1, juce::dontSendNotification);
    configureSlider(depth, -100, 100, 1, 0);
    configureSlider(attack, 1, 250, 1, 10);
    configureSlider(release, 1, 1000, 1, 100);
    for (auto* slider : {&depth, &attack, &release}) alignSettingsSliderRail(*slider);
    name.setInputRestrictions(48);
    for (auto* item : {&addSource, &removeSource, &resetShape, &addTarget, &removeTarget})
    {
        styleButton(*item);
        item->setWantsKeyboardFocus(true);
        setUiTitle(*item, item->getButtonText());
        panelContent.addAndMakeVisible(*item);
    }
    setUiCaption(bypass, "Bypass source");
    setUiTitle(bypass, "Bypass source");
    panelContent.addAndMakeVisible(bypass);
    setUiTitle(shape, "Draw modulation shape");
    shape.setComponentID("host-modulation-curve");
    panelContent.addAndMakeVisible(shape);
    layout = [this](juce::Rectangle<int> area) { layoutRows(withScrollGutter(area)); };
    source.onChange = [this] { showSource(); };
    addSource.onClick = [this] {
        if (draft.sources.size() >= HostModulationGraph::maxSources) return;
        auto& created = draft.sources.emplace_back();
        created.name = trf("Modulation {0}", {juce::String(static_cast<int>(draft.sources.size()))});
        if (!channels.empty()) created.followerChannel = channels.front().id;
        defaultShape(created);
        refillSources(static_cast<int>(draft.sources.size()) - 1);
    };
    removeSource.onClick = [this] {
        if (!selected()) return;
        const auto i = source.getSelectedItemIndex();
        draft.sources.erase(draft.sources.begin() + i);
        refillSources(i);
    };
    name.onTextChange = [this] {
        if (auto* row = selected())
        {
            row->name = name.getText().trim();
            source.changeItemText(source.getSelectedId(), row->name.isEmpty() ? tr("Unnamed source") : row->name);
        }
    };
    kind.onChange = [this] {
        if (auto* row = selected()) row->kind = static_cast<HostModulationKind>(kind.getSelectedItemIndex());
        showSource();
    };
    period.onChange = [this] { if (auto* row = selected()) row->period = static_cast<size_t>(period.getSelectedItemIndex()); };
    trigger.onChange = [this] { if (auto* row = selected()) row->reset = static_cast<HostModulationReset>(trigger.getSelectedItemIndex()); };
    bypass.onClick = [this] { if (auto* row = selected()) row->bypass = bypass.getToggleState(); };
    resetShape.onClick = [this] { if (auto* row = selected()) defaultShape(*row); shape.repaint(); };
    follower.onChange = [this] {
        const auto channel = follower.getSelectedItemIndex();
        if (auto* row = selected(); row && juce::isPositiveAndBelow(channel, static_cast<int>(channels.size())))
        {
            row->followerChannel = channels[static_cast<size_t>(channel)].id;
            owner.setSelectedItemIndex(channel, juce::dontSendNotification);
            refillTargets();
            refillAssignments(targets.getSelectedItemIndex());
        }
    };
    attack.onValueChange = [this] { if (auto* row = selected()) row->attackMs = static_cast<float>(attack.getValue()); };
    release.onValueChange = [this] { if (auto* row = selected()) row->releaseMs = static_cast<float>(release.getValue()); };
    owner.onChange = [this] { refillTargets(); };
    addTarget.onClick = [this] { addAssignment(); };
    removeTarget.onClick = [this] {
        if (auto* row = selected(); row && assignment())
        {
            const auto i = targets.getSelectedItemIndex();
            row->assignments.erase(row->assignments.begin() + i);
            refillAssignments(i);
        }
    };
    targets.onChange = [this] {
        const auto* row = assignment();
        depth.setValue(row ? row->depth * 100 : 0, juce::dontSendNotification);
        depth.setEnabled(row != nullptr);
        removeTarget.setEnabled(row != nullptr);
    };
    depth.onValueChange = [this] { if (auto* row = assignment()) row->depth = static_cast<float>(depth.getValue() / 100); };
    apply = [this] {
        if (submit && submit(draft)) return true;
        setStatus("The project changed before the modulation could be applied.");
        return false;
    };

    constexpr auto row = SettingsPanel::rowHeight + SettingsPanel::padding;
    constexpr auto content = 11 * row + 126 + SettingsPanel::padding;
    setPreferredContentSize(760, content, content);
    refillSources(0);
}

HostModulationSource* HostModulationView::selected()
{
    const auto row = source.getSelectedItemIndex();
    return juce::isPositiveAndBelow(row, static_cast<int>(draft.sources.size())) ? &draft.sources[static_cast<size_t>(row)] : nullptr;
}

HostModulationAssignment* HostModulationView::assignment()
{
    auto* row = selected();
    const auto i = targets.getSelectedItemIndex();
    return row && juce::isPositiveAndBelow(i, static_cast<int>(row->assignments.size())) ? &row->assignments[static_cast<size_t>(i)] : nullptr;
}

void HostModulationView::refillSources(int index)
{
    source.clear(juce::dontSendNotification);
    for (const auto& item : draft.sources)
        source.addItem(item.name.isEmpty() ? tr("Unnamed source") : item.name, source.getNumItems() + 1);
    if (source.getNumItems()) source.setSelectedItemIndex(std::clamp(index, 0, source.getNumItems() - 1), juce::dontSendNotification);
    else source.setText(tr("Unassigned"), juce::dontSendNotification);
    showSource();
}

void HostModulationView::showSource()
{
    // Each channel's target catalogue stays fixed for this dialog. Preserve the
    // candidate for Add target independently of the selected assignment.
    const auto priorChannel = owner.getSelectedItemIndex();
    const auto priorTarget = target.getSelectedItemIndex();
    auto* row = selected();
    showingFollower = row && row->kind == HostModulationKind::follower;
    for (auto* control : std::array<juce::Component*, 10>{&name, &kind, &period, &trigger, &follower, &attack, &release, &owner, &target, &bypass})
        control->setEnabled(row != nullptr);
    addSource.setEnabled(draft.sources.size() < HostModulationGraph::maxSources);
    removeSource.setEnabled(row != nullptr);
    resetShape.setEnabled(row && !showingFollower);
    shape.setVisible(!showingFollower);
    shape.setEnabled(row != nullptr);
    for (auto* control : std::array<juce::Component*, 6>{&follower, &followerLabel, &attack, &attackLabel, &release, &releaseLabel})
        control->setVisible(showingFollower);
    for (auto* control : std::array<juce::Component*, 5>{&period, &periodLabel, &trigger, &triggerLabel, &resetShape})
        control->setVisible(!showingFollower);
    owner.setEnabled(row && !showingFollower);
    if (row)
    {
        name.setText(row->name, juce::dontSendNotification);
        kind.setSelectedItemIndex(static_cast<int>(row->kind), juce::dontSendNotification);
        period.setSelectedItemIndex(static_cast<int>(row->period), juce::dontSendNotification);
        trigger.setSelectedItemIndex(static_cast<int>(row->reset), juce::dontSendNotification);
        bypass.setToggleState(row->bypass, juce::dontSendNotification);
        attack.setValue(row->attackMs, juce::dontSendNotification);
        release.setValue(row->releaseMs, juce::dontSendNotification);
        follower.clear(juce::dontSendNotification);
        auto index = -1;
        for (const auto& channel : channels)
        {
            if (channel.id == row->followerChannel) index = follower.getNumItems();
            follower.addItem(channel.name, follower.getNumItems() + 1);
        }
        if (index < 0)
        {
            index = follower.getNumItems();
            follower.addItem(tr("Missing channel"), index + 1);
        }
        follower.setSelectedItemIndex(index, juce::dontSendNotification);
        if (showingFollower) owner.setSelectedItemIndex(index < static_cast<int>(channels.size()) ? index : -1, juce::dontSendNotification);
        else if (owner.getSelectedItemIndex() < 0 && owner.getNumItems()) owner.setSelectedId(1, juce::dontSendNotification);
    }
    else name.clear();
    refillTargets();
    if (priorChannel == owner.getSelectedItemIndex() && juce::isPositiveAndBelow(priorTarget, target.getNumItems()))
        target.setSelectedItemIndex(priorTarget, juce::dontSendNotification);
    refillAssignments(0);
    if (layout) layout(panelContent.getLocalBounds());
    shape.repaint();
}

void HostModulationView::refillTargets()
{
    const auto channel = owner.getSelectedItemIndex();
    target.clear(juce::dontSendNotification);
    if (selected() && juce::isPositiveAndBelow(channel, static_cast<int>(channels.size())))
        for (const auto& candidate : channels[static_cast<size_t>(channel)].targets)
            target.addItem(candidate.label, target.getNumItems() + 1);
    if (target.getNumItems()) target.setSelectedId(1, juce::dontSendNotification);
    else target.setText(tr("Unassigned"), juce::dontSendNotification);
    addTarget.setEnabled(target.getNumItems() > 0 && selected()->assignments.size() < HostModulationSource::maxTargets);
}

void HostModulationView::refillAssignments(int index)
{
    targets.clear(juce::dontSendNotification);
    if (const auto* row = selected())
        for (const auto& assigned : row->assignments)
            targets.addItem(assigned.label + (available && !available(*row, assigned.target) ? " / " + tr("Suspended") : juce::String{}),
                            targets.getNumItems() + 1);
    if (targets.getNumItems()) targets.setSelectedItemIndex(std::clamp(index, 0, targets.getNumItems() - 1), juce::dontSendNotification);
    else targets.setText(tr("Unassigned"), juce::dontSendNotification);
    targets.setEnabled(targets.getNumItems() > 0);
    targets.onChange();
    addTarget.setEnabled(target.getNumItems() > 0 && selected()->assignments.size() < HostModulationSource::maxTargets);
}

void HostModulationView::addAssignment()
{
    auto* row = selected();
    const auto channel = owner.getSelectedItemIndex();
    const auto index = target.getSelectedItemIndex();
    if (!row || row->assignments.size() >= HostModulationSource::maxTargets ||
        !juce::isPositiveAndBelow(channel, static_cast<int>(channels.size()))) return;
    const auto& choice = channels[static_cast<size_t>(channel)];
    if (!juce::isPositiveAndBelow(index, static_cast<int>(choice.targets.size()))) return;
    const auto& item = choice.targets[static_cast<size_t>(index)];
    if (showingFollower && available && !available(*row, item.id))
    {
        setStatus("Choose a mixer control or insert on the follower channel.");
        return;
    }
    if (std::any_of(row->assignments.begin(), row->assignments.end(), [&](const auto& old) { return sameHostMacroTarget(old.target, item.id); }))
    {
        setStatus("That control is already assigned to this source.");
        return;
    }
    row->assignments.push_back({item.id, (choice.name + " / " + item.label).substring(0, 160), 0});
    refillAssignments(static_cast<int>(row->assignments.size()) - 1);
    setStatus({});
}

void HostModulationView::layoutRows(juce::Rectangle<int> area)
{
    const auto buttons = [&](juce::Button& first, juce::Button& second) {
        auto row = SettingsPanel::nextRow(area).withTrimmedLeft(SettingsPanel::labelWidth + SettingsPanel::padding);
        first.setBounds(row.removeFromLeft(145));
        row.removeFromLeft(SettingsPanel::padding);
        second.setBounds(row.removeFromLeft(145));
    };
    placeRow(area, sourceLabel, source);
    buttons(addSource, removeSource);
    placeRow(area, nameLabel, name);
    placeRow(area, kindLabel, kind);
    if (showingFollower)
    {
        placeRow(area, followerLabel, follower);
        placeRow(area, attackLabel, attack);
        placeRow(area, releaseLabel, release);
        bypass.setBounds(SettingsPanel::nextRow(area).withTrimmedLeft(SettingsPanel::labelWidth + SettingsPanel::padding));
    }
    else
    {
        placeRow(area, periodLabel, period);
        placeRow(area, triggerLabel, trigger);
        shape.setBounds(area.removeFromTop(126));
        area.removeFromTop(SettingsPanel::padding);
        buttons(bypass, resetShape);
    }
    placeRow(area, ownerLabel, owner);
    const auto fieldAction = [&](juce::Label& label, juce::ComboBox& field, juce::Button& action) {
        auto bounds = SettingsPanel::fieldBounds(SettingsPanel::nextRow(area), label);
        action.setBounds(bounds.removeFromRight(134));
        field.setBounds(bounds.withTrimmedRight(SettingsPanel::padding));
    };
    fieldAction(targetLabel, target, addTarget);
    fieldAction(targetsLabel, targets, removeTarget);
    placeRow(area, depthLabel, depth);
}
}
