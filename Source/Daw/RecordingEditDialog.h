#pragma once

#include "TimelineControls.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class RecordingEditDialog final : public juce::Component
{
    using Grid = SettingsPanel;
public:
    RecordingEditDialog(const char* title, const char* description, const char* field, const juce::String& value,
                        int limit, const juce::String& allowed, const char* action = "Apply",
                        TrackBadge badge = TrackBadge::waveform)
        : page(title, description, badge, 5), apply(action)
    {
        Grid::styleLabel(valueLabel, field);
        setUiTitle(input, field);
        input.setSelectAllWhenFocused(true);
        input.setInputRestrictions(limit, allowed);
        input.setText(value, false);
        rows.addAndMakeVisible(valueLabel);
        rows.addAndMakeVisible(input);
        scroll.setViewedComponent(&rows, false);
        scroll.setScrollBarsShown(true, false);
        options.addAndMakeVisible(scroll);
        page.addAndMakeVisible(options);
        page.layout = [this](juce::Rectangle<int> area) {
            options.setBounds(area.removeFromTop(Grid::heightForRows(rowCount())));
            const auto minimumHeight = rowCount() * (Grid::rowHeight + Grid::padding) - Grid::padding;
            layoutSettingsScroll(scroll, rows, options.contentBounds(), minimumHeight);
            auto available = rows.getLocalBounds();
            if (gridChoice.isVisible())
                gridChoice.setBounds(Grid::fieldBounds(Grid::nextRow(available), gridLabel));
            if (referenceChoice.isVisible())
                referenceChoice.setBounds(Grid::fieldBounds(Grid::nextRow(available), referenceLabel));
            input.setBounds(Grid::fieldBounds(Grid::nextRow(available), valueLabel));
            if (extraInput.isVisible())
                extraInput.setBounds(Grid::fieldBounds(Grid::nextRow(available), extraLabel));
        };
        addAndMakeVisible(page);
        for (auto* button : {&cancel, &apply})
        {
            setUiTitle(*button, button->getButtonText());
            styleButton(*button);
            button->setWantsKeyboardFocus(true);
            addAndMakeVisible(*button);
        }
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        Grid::styleLabel(message, "");
        addAndMakeVisible(message);
        cancel.onClick = [this] { close(); };
        input.onReturnKey = [this] { apply.triggerClick(); };
        input.onEscapeKey = [this] { close(); };
        apply.onClick = [this] {
            if (onSubmit)
            {
                const auto error = onSubmit(input.getText().trim(), gridChoice.getSelectedId(), extraInput.getText().trim());
                if (error.isNotEmpty())
                {
                    message.setText(tr(error), juce::dontSendNotification);
                    return;
                }
            }
            if (onApply) onApply(input.getText().trim(), gridChoice.getSelectedId(), referenceChoice.getSelectedId());
            close();
        };
        updateSize();
    }

    void addTimingChoices(const juce::StringArray& references)
    {
        addChoice(gridChoice, gridLabel, "Grid", {"1/4", "1/8", "1/16", "1/32"}, 3);
        if (!references.isEmpty())
            addChoice(referenceChoice, referenceLabel, "Reference track", references, 1);
        updateSize();
    }

    void addMode(const char* label, const juce::StringArray& values, std::function<juce::String(int)> valueForMode)
    {
        addChoice(gridChoice, gridLabel, label, values, 1);
        if (valueForMode)
            gridChoice.onChange = [this, valueForMode = std::move(valueForMode)] {
                input.setText(valueForMode(gridChoice.getSelectedId()), false);
                input.selectAll();
            };
        updateSize();
    }

    void addTextField(const char* label, int limit, const juce::String& value = {}, const juce::String& allowed = {})
    {
        Grid::styleLabel(extraLabel, label);
        setUiTitle(extraInput, label);
        extraInput.setSelectAllWhenFocused(true);
        extraInput.setInputRestrictions(limit, allowed);
        extraInput.setText(value, false);
        extraInput.onReturnKey = [this] { apply.triggerClick(); };
        extraInput.onEscapeKey = [this] { close(); };
        rows.addAndMakeVisible(extraLabel);
        rows.addAndMakeVisible(extraInput);
        updateSize();
    }

    std::function<void(juce::String, int grid, int reference)> onApply;
    std::function<juce::String(juce::String, int mode, juce::String)> onSubmit;

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + Grid::padding);
        message.setBounds(layoutSettingsFooter(footer.withTrimmedBottom(Grid::padding).reduced(Grid::padding, 0), cancel, apply));
        page.setBounds(area);
    }
    void parentHierarchyChanged() override
    {
        if (focusedOnOpen || !isShowing()) return;
        const auto safe = juce::Component::SafePointer<RecordingEditDialog>(this);
        juce::MessageManager::callAsync([safe] {
            auto* form = safe.getComponent();
            if (form == nullptr || form->focusedOnOpen || !form->isShowing()) return;
            form->focusedOnOpen = true;
            if (!form->scroll.getViewArea().contains(form->input.getBounds()))
                form->scroll.setViewPosition(0, form->input.getY());
            form->input.grabKeyboardFocus();
            form->input.selectAll();
        });
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (!key.isKeyCode(juce::KeyPress::returnKey))
            return false;
        apply.triggerClick();
        return true;
    }

private:
    void addChoice(juce::ComboBox& control, juce::Label& label, const char* name, const juce::StringArray& values, int initial)
    {
        Grid::styleLabel(label, name);
        Grid::styleChoice(control, name);
        control.addItemList(values, 1);
        control.setSelectedId(initial, juce::dontSendNotification);
        rows.addAndMakeVisible(label);
        rows.addAndMakeVisible(control);
    }
    int rowCount() const
    {
        return 1 + static_cast<int>(gridChoice.isVisible()) + static_cast<int>(referenceChoice.isVisible()) +
               static_cast<int>(extraInput.isVisible());
    }
    void updateSize()
    {
        setSize(530, 3 * Grid::padding + SettingsPage::headerHeight + Grid::heightForRows(rowCount()) + settingsFooterHeight);
    }
    void close()
    {
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->exitModalState(0);
    }

    SettingsPage page;
    SettingsPanel options {"Options"};
    juce::Component rows;
    juce::Viewport scroll;
    SettingsTextEditor input, extraInput;
    juce::ComboBox gridChoice, referenceChoice;
    juce::Label valueLabel, gridLabel, referenceLabel, extraLabel, message;
    juce::TextButton cancel {"Cancel"}, apply;
    bool focusedOnOpen = false;
};
}
