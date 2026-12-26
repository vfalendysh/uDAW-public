#pragma once

#include "TimelineControls.h"
#include "OscControl.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class RemoteSettingsView final : public juce::Component
{
public:
    static constexpr int minimumContentHeight = SettingsPanel::heightForRows(3) +
        SettingsPanel::padding + 2 * SettingsPanel::rowHeight;

    explicit RemoteSettingsView(const OscSettings& initial)
    {
        addAndMakeVisible(connection);
        SettingsPanel::styleChoice(mode, "Listen on");
        for (const auto* choice : {"Off", "This PC", "Local network"})
            mode.addItem(tr(choice), mode.getNumItems() + 1);
        mode.setSelectedId(initial.mode + 1, juce::dontSendNotification);
        port.setTitle(tr("UDP port"));
        port.setInputRestrictions(5, "0123456789");
        port.setText(juce::String(initial.port), false);
        key.setTitle(tr("OSC key"));
        key.setInputRestrictions(32, "0123456789abcdef");
        key.setText(initial.key, false);
        SettingsPanel::styleLabel(modeLabel, "Listen on");
        SettingsPanel::styleLabel(portLabel, "UDP port");
        SettingsPanel::styleLabel(keyLabel, "OSC key");
        for (auto* label : {&modeLabel, &portLabel, &keyLabel})
            connection.addAndMakeVisible(*label);
        for (auto* field : std::array<juce::Component*, 3>{&mode, &port, &key})
            connection.addAndMakeVisible(*field);
        styleButton(generate);
        setUiCaption(generate, "Generate key");
        generate.onClick = [this] { key.setText(OscSettings::newKey(), false); };
        mode.onChange = [this] {
            if (mode.getSelectedId() == 3 && key.getText().isEmpty())
                generate.onClick();
        };
        connection.addAndMakeVisible(generate);
        SettingsPanel::styleLabel(hint, "Local network requires a key. Use /udaw/<key>/play to start playback.");
        hint.setColour(juce::Label::textColourId, secondary);
        addAndMakeVisible(hint);
    }

    OscSettings value() const { return {mode.getSelectedId() - 1, port.getText().getIntValue(), key.getText()}; }

    void resized() override
    {
        using Grid = SettingsPanel;
        auto area = getLocalBounds();
        connection.setBounds(area.removeFromTop(Grid::heightForRows(3)));
        auto rows = connection.contentBounds();
        mode.setBounds(Grid::fieldBounds(Grid::nextRow(rows), modeLabel));
        port.setBounds(Grid::fieldBounds(Grid::nextRow(rows), portLabel));
        auto keyRow = Grid::fieldBounds(Grid::nextRow(rows), keyLabel);
        generate.setBounds(keyRow.removeFromRight(116));
        key.setBounds(keyRow.withTrimmedRight(Grid::padding));
        area.removeFromTop(Grid::padding);
        hint.setBounds(area.reduced(Grid::padding, 0).removeFromTop(2 * Grid::rowHeight));
    }

private:
    juce::ComboBox mode;
    SettingsTextEditor port, key;
    juce::Label modeLabel, portLabel, keyLabel, hint;
    juce::TextButton generate;
    SettingsPanel connection {"OSC connection"};
};
}
