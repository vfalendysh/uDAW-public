#pragma once

#include "DawShortcuts.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class ShortcutsSettingsView final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit ShortcutsSettingsView(shortcuts::Profile initial) : profile(std::move(initial))
    {
        setWantsKeyboardFocus(true);
        addAndMakeVisible(section);
        SettingsPanel::styleLabel(presetLabel, "Shortcut preset");
        SettingsPanel::styleLabel(searchLabel, "Search commands");
        SettingsPanel::styleLabel(actionLabel, "Command");
        SettingsPanel::styleLabel(keyLabel, "Shortcut");
        actionLabel.setBorderSize({});
        keyLabel.setBorderSize({});
        SettingsPanel::styleChoice(preset, "Shortcut preset");
        setUiTitle(search, "Search commands");
        search.setColour(juce::TextEditor::backgroundColourId, background);
        search.setColour(juce::TextEditor::outlineColourId, grid);
        search.setColour(juce::TextEditor::textColourId, text);
        for (auto* label : {&presetLabel, &searchLabel, &actionLabel, &keyLabel, &status})
            section.addAndMakeVisible(*label);
        section.addAndMakeVisible(preset);
        section.addAndMakeVisible(search);
        section.addAndMakeVisible(list);
        status.setColour(juce::Label::textColourId, secondary);
        status.setBorderSize({});
        list.setTitle(tr("Keyboard shortcuts"));
        list.setColour(juce::ListBox::backgroundColourId, background);
        list.setRowHeight(SettingsPanel::rowHeight);
        list.setModel(this);
        for (auto* button : {&change, &clear, &reset, &resetAll})
        {
            setUiTitle(*button, button->getButtonText());
            setUiCaption(*button, button->getButtonText());
            styleButton(*button);
            section.addAndMakeVisible(*button);
        }
        for (size_t i = 0; i < shortcuts::presetNames.size(); ++i)
            preset.addItem(tr(shortcuts::presetNames[i]), static_cast<int>(i) + 1);
        preset.setSelectedId(static_cast<int>(profile.preset) + 1, juce::dontSendNotification);
        preset.onChange = [this] {
            const auto index = preset.getSelectedId() - 1;
            if (!juce::isPositiveAndBelow(index, static_cast<int>(shortcuts::presetNames.size()))) return;
            profile = {};
            profile.preset = static_cast<shortcuts::Preset>(index);
            refresh();
        };
        search.onTextChange = [this] { refresh(); };
        change.onClick = [this] { beginCapture(); };
        clear.onClick = [this] {
            if (const auto* action = selected())
            {
                profile.overrides[action->id] = {};
                refresh();
            }
        };
        reset.onClick = [this] { resetSelected(); };
        resetAll.onClick = [this] {
            profile.overrides.clear();
            refresh();
        };
        refresh();
    }

    ~ShortcutsSettingsView() override { list.setModel(nullptr); }
    const shortcuts::Profile& value() const { return profile; }

    bool keyPressed(const juce::KeyPress& press) override
    {
        if (!capturing) return false;
        if (press.getKeyCode() == juce::KeyPress::escapeKey)
            stopCapture();
        else
        {
            const auto key = shortcuts::fromPress(press);
            if (!key || !shortcuts::valid(key))
                showStatus(tr("This key is reserved. Choose a different shortcut."));
            else if (const auto* conflict = profile.match(key, capturing))
                showStatus(trf("Already assigned to {0}.", {tr(conflict->label)}));
            else
            {
                profile.overrides[capturing] = key;
                refresh();
            }
        }
        return true;
    }

    void resized() override
    {
        section.setBounds(getLocalBounds());
        auto rows = section.contentBounds();
        auto buttons = rows.removeFromBottom(SettingsPanel::rowHeight);
        int remaining = 4;
        for (auto* button : {&change, &clear, &reset, &resetAll})
            button->setBounds(SettingsPanel::nextColumn(buttons, remaining--));
        rows.removeFromBottom(SettingsPanel::padding);
        status.setBounds(rows.removeFromBottom(SettingsPanel::rowHeight));
        rows.removeFromBottom(SettingsPanel::padding);
        preset.setBounds(SettingsPanel::fieldBounds(SettingsPanel::nextRow(rows), presetLabel));
        search.setBounds(SettingsPanel::fieldBounds(SettingsPanel::nextRow(rows), searchLabel));
        auto headings = SettingsPanel::nextRow(rows);
        list.setBounds(rows);
        headings = headings.withWidth(list.getViewport()->getViewWidth()).reduced(6, 0);
        keyLabel.setBounds(headings.removeFromRight(keyColumn));
        actionLabel.setBounds(headings);
    }

private:
    static constexpr int keyColumn = 128;
    const shortcuts::Action* selected() const
    {
        return juce::isPositiveAndBelow(list.getSelectedRow(), static_cast<int>(rows.size()))
            ? rows[static_cast<size_t>(list.getSelectedRow())] : nullptr;
    }

    void refresh()
    {
        const auto previous = selected();
        const auto filter = search.getText().trim();
        rows.clear();
        for (const auto& action : shortcuts::actions)
        {
            const auto keys = profile.keys(action);
            const auto matches = [&](shortcuts::Key key) { return key && key.description().containsIgnoreCase(filter); };
            if (filter.isEmpty() || tr(action.label).containsIgnoreCase(filter) || tr(action.category).containsIgnoreCase(filter) ||
                matches(keys[0]) || matches(keys[1]))
                rows.push_back(&action);
        }
        list.updateContent();
        resized();
        const auto found = std::find(rows.begin(), rows.end(), previous);
        if (found == rows.end()) list.deselectAllRows();
        else list.selectRow(static_cast<int>(found - rows.begin()), false);
        stopCapture();
        list.repaint();
    }

    int getNumRows() override { return static_cast<int>(rows.size()); }

    juce::String getNameForRow(int row) override
    {
        return juce::isPositiveAndBelow(row, getNumRows()) ? tr(rows[static_cast<size_t>(row)]->label) : juce::String{};
    }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool highlighted) override
    {
        if (!juce::isPositiveAndBelow(row, getNumRows())) return;
        const auto& item = *rows[static_cast<size_t>(row)];
        if (highlighted) g.fillAll(interfaceColours.active);
        else if (row % 2 != 0) g.fillAll(panel);
        auto area = juce::Rectangle<int>{0, 0, width, height}.reduced(6, 0);
        auto keyArea = area.removeFromRight(keyColumn);
        const auto binding = profile.keys(item);
        auto caption = binding[0] ? binding[0].description() : tr("Unassigned");
        if (binding[1]) caption += " / " + binding[1].description();
        g.setFont(juce::FontOptions(13.0f));
        g.setColour(highlighted ? text : secondary);
        g.drawFittedText(caption, keyArea, juce::Justification::centredLeft, 1);
        g.setColour(text);
        g.drawFittedText(tr(item.label), area, juce::Justification::centredLeft, 1);
    }

    void selectedRowsChanged(int) override { stopCapture(); }
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { beginCapture(); }
    void returnKeyPressed(int) override { beginCapture(); }

    void showStatus(const juce::String& message) { status.setText(message, juce::dontSendNotification); }

    void beginCapture()
    {
        if (const auto* action = selected())
        {
            capturing = action->id;
            showStatus(tr("Press a shortcut. Esc cancels."));
            if (isShowing()) grabKeyboardFocus();
        }
    }

    void stopCapture()
    {
        capturing = 0;
        showStatus({});
        const auto* action = selected();
        change.setEnabled(action != nullptr);
        clear.setEnabled(action && static_cast<bool>(profile.keys(*action)[0]));
        reset.setEnabled(action && profile.overrides.contains(action->id));
        resetAll.setEnabled(!profile.overrides.empty());
    }

    void resetSelected()
    {
        const auto* action = selected();
        if (!action) return;
        auto updated = profile;
        updated.overrides.erase(action->id);
        for (const auto key : updated.keys(*action))
            if (const auto* conflict = updated.match(key, action->id))
            {
                showStatus(trf("Already assigned to {0}.", {tr(conflict->label)}));
                return;
            }
        profile = std::move(updated);
        refresh();
    }

    shortcuts::Profile profile;
    SettingsPanel section{"Keyboard shortcuts"};
    juce::Label presetLabel, searchLabel, actionLabel, keyLabel, status;
    juce::ComboBox preset;
    juce::TextEditor search;
    juce::TextButton change{"Change"}, clear{"Clear"}, reset{"Reset key"}, resetAll{"Reset all"};
    juce::ListBox list;
    std::vector<const shortcuts::Action*> rows;
    int capturing = 0;
};
}
