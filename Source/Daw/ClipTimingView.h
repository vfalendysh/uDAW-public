#pragma once

#include "TimelineControls.h"
#include "../Shared/Ui/SettingsPanel.h"
#include <charconv>

namespace studio
{
class ClipTimingView final : public juce::Component
{
    using Grid = SettingsPanel;
    enum Field { start, end, length, offset, count };
public:
    ClipTimingView(const Clip& clip, double projectRate) : workingRate(projectRate), sourceRate(clip.source->rate)
    {
        constexpr std::array names {"Start position", "End position", "Length", "Source offset"};
        for (size_t index = 0; index < fields.size(); ++index)
        {
            auto& field = fields[index];
            const auto label = index == offset && clip.loop ? "Loop phase" : names[index];
            Grid::styleLabel(labels[index], label);
            setUiTitle(field, label);
            field.setInputRestrictions(24, "0123456789.");
            field.setSelectAllWhenFocused(true);
            field.onTextChange = [this, index] {
                if (index != offset) updateLinkedField(index == end ? length : end);
            };
            field.onReturnKey = [this] { apply.triggerClick(); };
            rows.addAndMakeVisible(labels[index]);
            rows.addAndMakeVisible(field);
        }
        Grid::styleLabel(unitsLabel, "Time units");
        Grid::styleChoice(units, "Time units");
        units.addItem(tr("Seconds"), 1);
        units.addItem(tr("Milliseconds"), 2);
        units.addItem(tr("Samples"), 3);
        units.setSelectedId(displayUnits, juce::dontSendNotification);
        units.onChange = [this] {
            const auto timing = values();
            if (!timing)
            {
                units.setSelectedId(displayUnits, juce::dontSendNotification);
                showError("Enter valid clip times.");
                return;
            }
            displayUnits = units.getSelectedId();
            display(*timing);
        };
        rows.addAndMakeVisible(unitsLabel);
        rows.addAndMakeVisible(units);
        scroll.setViewedComponent(&rows, false);
        scroll.setScrollBarsShown(true, false);
        panelBox.addAndMakeVisible(scroll);
        page.addAndMakeVisible(panelBox);
        page.layout = [this](juce::Rectangle<int> area) {
            panelBox.setBounds(area.removeFromTop(panelHeight));
            layoutSettingsScroll(scroll, rows, panelBox.contentBounds(), count * (Grid::rowHeight + Grid::padding) + Grid::rowHeight);
            auto fieldsArea = rows.getLocalBounds();
            units.setBounds(Grid::fieldBounds(Grid::nextRow(fieldsArea), unitsLabel));
            for (size_t index = 0; index < fields.size(); ++index)
                fields[index].setBounds(Grid::fieldBounds(Grid::nextRow(fieldsArea), labels[index]));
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
        apply.onClick = [this] {
            const auto timing = values();
            if (!timing)
            {
                showError("Enter valid clip times.");
                return;
            }
            const auto error = submit ? submit((*timing)[start], (*timing)[length], (*timing)[offset]) : juce::String{};
            if (error.isNotEmpty()) showError(error);
            else close();
        };
        display({clip.start, clip.end(), clip.duration(), clip.in});
        setSize(560, SettingsPage::headerHeight + panelHeight + 3 * Grid::padding + settingsFooterHeight);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + Grid::padding);
        message.setBounds(layoutSettingsFooter(footer.withTrimmedBottom(Grid::padding).reduced(Grid::padding, 0), cancel, apply));
        page.setBounds(area);
    }

    std::function<juce::String(double startSeconds, double lengthSeconds, double offsetSeconds)> submit;

private:
    using Values = std::array<double, count>;
    static constexpr int panelHeight = Grid::heightForRows(count + 1);

    double scale(size_t field) const
    {
        return displayUnits == 1 ? 1.0 : displayUnits == 2 ? 1000.0 : field == offset ? sourceRate : workingRate;
    }

    std::optional<double> value(size_t index) const
    {
        const auto input = fields[index].getText().trim();
        const auto* first = input.toRawUTF8();
        const auto* finish = first + input.getNumBytesAsUTF8();
        double number = 0;
        const auto parsed = std::from_chars(first, finish, number, std::chars_format::fixed);
        if (parsed.ec != std::errc{} || parsed.ptr != finish || !std::isfinite(number) || number < 0)
            return std::nullopt;
        return number / scale(index);
    }

    std::optional<Values> values() const
    {
        Values timing {};
        for (size_t field = 0; field < timing.size(); ++field)
        {
            const auto current = value(field);
            if (!current) return std::nullopt;
            timing[field] = *current;
        }
        return timing;
    }

    void displayValue(size_t field, double time)
    {
        fields[field].setText(juce::String(time * scale(field), displayUnits == 1 ? 9 : 6), false);
    }

    void display(const Values& timing)
    {
        for (size_t field = 0; field < timing.size(); ++field) displayValue(field, timing[field]);
    }

    void updateLinkedField(Field changed)
    {
        const auto begin = value(start), opposite = value(changed == end ? length : end);
        if (!begin || !opposite) return;
        if (changed == length && *opposite < *begin)
            fields[length].setText({}, false);
        else
            displayValue(changed, changed == length ? *opposite - *begin : *begin + *opposite);
    }

    void showError(const juce::String& error)
    {
        message.setText(tr(error), juce::dontSendNotification);
    }

    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->exitModalState(0);
    }

    const double workingRate, sourceRate;
    SettingsPage page {"Clip timing", "Set the position and the part of the source to play.", TrackBadge::waveform, 5};
    Grid panelBox {"Position and source"};
    juce::Component rows;
    juce::Viewport scroll;
    std::array<SettingsTextEditor, count> fields;
    std::array<juce::Label, count> labels;
    juce::ComboBox units;
    juce::Label unitsLabel, message;
    juce::TextButton cancel {"Cancel"}, apply {"Apply"};
    int displayUnits = 1;
};
}
