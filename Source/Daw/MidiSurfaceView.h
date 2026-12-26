#pragma once

#include "TimelineControls.h"
#include "MidiSurface.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class MidiSurfaceView final : public juce::Component, private juce::ListBoxModel
{
    using Grid = SettingsPanel;
    static constexpr int connectionHeight = Grid::heightForRows(3);
    static constexpr int mappingControlsHeight = Grid::heightForRows(3) + Grid::padding;
    static constexpr int minimumPanelsHeight = connectionHeight + Grid::padding + mappingControlsHeight + 2 * Grid::rowHeight;
    static constexpr int preferredPanelsHeight = minimumPanelsHeight + 2 * Grid::rowHeight;

public:
    MidiSurfaceView(MidiSurfaceSettings initial, juce::Array<juce::MidiDeviceInfo> inputs, juce::Array<juce::MidiDeviceInfo> outputs)
        : draft(std::move(initial)), inputDevices(std::move(inputs)), outputDevices(std::move(outputs))
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(viewport);
        viewport.setViewedComponent(&panels, false);
        viewport.setScrollBarsShown(true, false);
        panels.addAndMakeVisible(connection);
        panels.addAndMakeVisible(mappingPanel);
        page.layout = [this](juce::Rectangle<int> area) {
            viewport.setBounds(area);
            const auto height = std::max(minimumPanelsHeight, area.getHeight());
            const auto scrollbar = height > area.getHeight() ? viewport.getScrollBarThickness() : 0;
            panels.setSize(std::max(0, area.getWidth() - scrollbar), height);
            layoutPanels(panels.getLocalBounds());
        };

        showDevice(input, inputDevices, draft.input, draft.inputName);
        showDevice(output, outputDevices, draft.output, draft.outputName);
        input.onChange = [this] {
            syncDevice(input, inputDevices, draft.input, draft.inputName);
            stopLearning();
            syncButtons();
        };
        output.onChange = [this] { syncDevice(output, outputDevices, draft.output, draft.outputName); };
        mode.addItem(tr("MIDI Learn"), 1);
        mode.addItem(tr("Eight-fader surface"), 2);
        mode.setSelectedId(draft.mackie ? 2 : 1, juce::dontSendNotification);
        mode.onChange = [this] {
            stopLearning();
            draft.mackie = mode.getSelectedId() == 2;
            setMessage({});
            syncButtons();
        };
        for (size_t i = 0; i < surfaceActionNames.size(); ++i)
            action.addItem(tr(surfaceActionNames[i]), static_cast<int>(i) + 1);
        action.setSelectedId(1, juce::dontSendNotification);
        action.onChange = [this] { stopLearning(); syncButtons(); };
        slot.addItem(tr("Selected track"), 1);
        for (int i = 1; i <= 8; ++i)
            slot.addItem(trf("Bank strip {0}", {juce::String(i)}), i + 1);
        slot.setSelectedId(1, juce::dontSendNotification);
        slot.onChange = [this] { stopLearning(); };
        addChoice(connection, mode, modeLabel, "Control protocol");
        addChoice(connection, input, inputLabel, "Control input");
        addChoice(connection, output, outputLabel, "Feedback output");
        addChoice(mappingPanel, action, actionLabel, "Control to learn");
        addChoice(mappingPanel, slot, slotLabel, "Track");
        for (auto* button : {&learn, &remove, &fourSwitchPreset})
        {
            styleButton(*button);
            mappingPanel.addAndMakeVisible(*button);
        }
        for (auto* button : {&cancel, &apply})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        learn.onClick = [this] {
            if (waiting)
            {
                stopLearning();
                return;
            }
            waiting = true;
            setUiCaption(learn, "Cancel Learn");
            setMessage(isSurfaceFader(selectedAction()) ? "Move a MIDI fader or knob." : "Press a MIDI button or key.");
            if (learningChanged) learningChanged(draft.input);
        };
        remove.onClick = [this] {
            const auto row = mappings.getSelectedRow();
            if (!juce::isPositiveAndBelow(row, static_cast<int>(draft.bindings.size())))
                return;
            draft.bindings.erase(draft.bindings.begin() + row);
            mappings.deselectAllRows();
            mappings.updateContent();
            syncButtons();
        };
        fourSwitchPreset.setTooltip(tr("Map channel 1 CC 20–23 to Jog Back, Jog Forward, Play / Pause, and Record / End Take."));
        fourSwitchPreset.onClick = [this] {
            stopLearning();
            if (!applyFourSwitchPreset(draft))
            {
                setMessage("Remove a mapping before adding another.");
                return;
            }
            mappings.updateContent();
            mappings.deselectAllRows();
            setMessage("Use channel 1, CC 20–23, with 127 on press and 0 on release.");
        };
        cancel.onClick = [this] { close(); };
        apply.onClick = [this] {
            stopLearning();
            if (onApply && onApply(draft)) close();
            else setMessage("Could not save MIDI control settings.");
        };
        mappings.setModel(this);
        mappings.setRowHeight(Grid::rowHeight);
        mappings.setColour(juce::ListBox::backgroundColourId, background);
        mappings.setColour(juce::ListBox::outlineColourId, grid);
        mappings.setOutlineThickness(1);
        mappingPanel.addAndMakeVisible(mappings);
        message.setColour(juce::Label::textColourId, secondary);
        message.setBorderSize({});
        addAndMakeVisible(message);
        syncButtons();
        setSize(594, SettingsPage::headerHeight + preferredPanelsHeight + 3 * Grid::padding + settingsFooterHeight);
    }

    ~MidiSurfaceView() override { mappings.setModel(nullptr); }

    void accept(const SurfaceSignal& signal)
    {
        if (!waiting || !signal.learned || (signal.control.note && signal.value == 0))
            return;
        SurfaceBinding next {signal.control, selectedAction(), isSurfaceTrackAction(selectedAction()) ? slot.getSelectedId() - 2 : -1};
        if (!next.valid())
            return;
        std::erase_if(draft.bindings, [&](const SurfaceBinding& binding) {
            return binding.key == next.key || (binding.action == next.action && binding.slot == next.slot);
        });
        if (draft.bindings.size() >= MidiSurfaceSettings::maxBindings)
        {
            stopLearning();
            setMessage("Remove a mapping before adding another.");
            return;
        }
        draft.bindings.push_back(next);
        stopLearning();
        setMessage(trf("{0} mapped to {1}.", {controlName(next.key), bindingName(next)}));
        mappings.updateContent();
        mappings.selectRow(static_cast<int>(draft.bindings.size()) - 1);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds().withTrimmedBottom(Grid::padding);
        const auto footer = area.removeFromBottom(settingsFooterHeight).reduced(Grid::padding, 0);
        message.setBounds(layoutSettingsFooter(footer, cancel, apply));
        page.setBounds(area);
    }

    std::function<void(const juce::String&)> learningChanged;
    std::function<bool(const MidiSurfaceSettings&)> onApply;

private:
    static void addChoice(SettingsPanel& section, juce::ComboBox& choice, juce::Label& label, const char* caption)
    {
        Grid::styleChoice(choice, caption);
        Grid::styleLabel(label, caption);
        section.addAndMakeVisible(label);
        section.addAndMakeVisible(choice);
    }

    void layoutPanels(juce::Rectangle<int> area)
    {
        connection.setBounds(area.removeFromTop(connectionHeight));
        area.removeFromTop(Grid::padding);
        mappingPanel.setBounds(area);
        auto rows = connection.contentBounds();
        mode.setBounds(Grid::fieldBounds(Grid::nextRow(rows), modeLabel));
        input.setBounds(Grid::fieldBounds(Grid::nextRow(rows), inputLabel));
        output.setBounds(Grid::fieldBounds(Grid::nextRow(rows), outputLabel));

        rows = mappingPanel.contentBounds();
        action.setBounds(Grid::fieldBounds(Grid::nextRow(rows), actionLabel));
        slot.setBounds(Grid::fieldBounds(Grid::nextRow(rows), slotLabel));
        auto buttons = Grid::nextRow(rows);
        remove.setBounds(buttons.removeFromRight(130));
        buttons.removeFromRight(Grid::padding);
        learn.setBounds(buttons.removeFromRight(130));
        buttons.removeFromRight(Grid::padding);
        fourSwitchPreset.setBounds(buttons.removeFromLeft(170));
        mappings.setBounds(rows);
    }

    SurfaceAction selectedAction() const { return static_cast<SurfaceAction>(action.getSelectedId() - 1); }

    static void showDevice(juce::ComboBox& combo, juce::Array<juce::MidiDeviceInfo>& devices,
                           const juce::String& current, const juce::String& currentName)
    {
        combo.addItem(tr("None"), 1);
        if (current.isNotEmpty() && std::none_of(devices.begin(), devices.end(), [&](const auto& device) { return device.identifier == current; }))
            devices.add({currentName + " (unavailable)", current});
        int choice = 1;
        for (int i = 0; i < devices.size(); ++i)
        {
            const auto& device = devices.getReference(i);
            combo.addItem(device.name, i + 2);
            if (device.identifier == current)
                choice = i + 2;
        }
        combo.setSelectedId(choice, juce::dontSendNotification);
    }

    static void syncDevice(const juce::ComboBox& combo, const juce::Array<juce::MidiDeviceInfo>& devices,
                           juce::String& identifier, juce::String& name)
    {
        const auto index = combo.getSelectedId() - 2;
        identifier = index < 0 ? juce::String{} : devices.getReference(index).identifier;
        name = index < 0 ? juce::String{} : devices.getReference(index).name;
    }

    static juce::String controlName(const SurfaceKey& key)
    {
        const auto channel = juce::String(key.channel);
        if (key.pitch)
            return trf("Fader / Ch {0}", {channel});
        return trf(key.note ? "Note {0} / Ch {1}" : "CC {0} / Ch {1}", {juce::String(key.number), channel});
    }

    static juce::String bindingName(const SurfaceBinding& binding)
    {
        auto name = tr(surfaceActionNames[static_cast<size_t>(binding.action)]);
        if (isSurfaceTrackAction(binding.action))
            name += " / " + (binding.slot < 0 ? tr("Selected track")
                                             : trf("Bank strip {0}", {juce::String(binding.slot + 1)}));
        return name;
    }

    void setMessage(const juce::String& status) { message.setText(tr(status), juce::dontSendNotification); }

    void syncButtons()
    {
        action.setEnabled(!draft.mackie);
        slot.setEnabled(!draft.mackie && isSurfaceTrackAction(selectedAction()));
        learn.setEnabled(!draft.mackie && draft.input.isNotEmpty());
        remove.setEnabled(!draft.mackie && mappings.getSelectedRow() >= 0);
        fourSwitchPreset.setEnabled(!draft.mackie);
        mappings.setEnabled(!draft.mackie);
        if (draft.mackie)
            setMessage(tr("Choose the controller's input and matching feedback port."));
    }

    void stopLearning()
    {
        if (!std::exchange(waiting, false))
            return;
        setUiCaption(learn, "Learn");
        setMessage({});
        if (learningChanged) learningChanged({});
    }

    int getNumRows() override { return static_cast<int>(draft.bindings.size()); }

    void selectedRowsChanged(int) override { syncButtons(); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow(row, getNumRows()))
            return;
        if (selected)
            g.fillAll(interfaceColours.active);
        const auto& entry = draft.bindings[static_cast<size_t>(row)];
        g.setColour(text);
        g.setFont(12);
        auto rowBounds = juce::Rectangle<int>(width, height).reduced(Grid::padding, 0);
        const auto controller = rowBounds.removeFromRight(130);
        g.drawFittedText(bindingName(entry), rowBounds.withTrimmedRight(Grid::padding), juce::Justification::centredLeft, 1);
        g.setColour(secondary);
        g.drawText(controlName(entry.key), controller, juce::Justification::centredRight);
    }

    void close()
    {
        stopLearning();
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState(0);
    }

    MidiSurfaceSettings draft;
    juce::Array<juce::MidiDeviceInfo> inputDevices, outputDevices;
    SettingsPage page {"MIDI Control", "Connect a controller and map its controls to uDAW.", TrackBadge::piano, 7};
    SettingsPanel connection {"Connection"}, mappingPanel {"Mappings"};
    juce::Component panels;
    juce::Viewport viewport;
    juce::Label inputLabel, outputLabel, modeLabel, actionLabel, slotLabel;
    juce::ComboBox input, output, mode, action, slot;
    juce::TextButton learn {tr("Learn")}, remove {tr("Remove mapping")}, cancel {tr("Cancel")}, apply {tr("Apply")};
    juce::TextButton fourSwitchPreset {tr("Four-switch transport preset")};
    juce::ListBox mappings;
    juce::Label message;
    bool waiting = false;
};
}
