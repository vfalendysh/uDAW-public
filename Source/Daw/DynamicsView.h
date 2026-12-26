#pragma once

#include "TransportControls.h"
#include "TimelineControls.h"
#include "../Shared/Ui/AudioToolView.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class DynamicsView final : public juce::Component
{
    using Kind = DynamicsProcessor;
    using Grid = SettingsPanel;

public:
    explicit DynamicsView(DynamicsSettings initial) : settings(initial)
    {
        addAndMakeVisible(page);
        page.addAndMakeVisible(chain);
        page.addAndMakeVisible(controls);
        for (const auto kind : DynamicsSettings::defaultOrder)
        {
            const auto slot = DynamicsSettings::index(kind);
            auto& select = selectors[slot];
            styleButton(select);
            setUiCaption(select, DynamicsSettings::names[slot]);
            setUiTitle(select, DynamicsSettings::names[slot]);
            select.onClick = [this, kind] { selected = kind; refresh(); };
            chain.addAndMakeVisible(select);
            auto& power = powers[slot];
            power.onClick = [this, kind] {
                selected = kind;
                settings[kind].enabled = !settings[kind].enabled;
                publish();
            };
            chain.addAndMakeVisible(power);
        }
        Grid::styleLabel(processorName, "Compressor");
        controls.addAndMakeVisible(processorName);
        setUiCaption(quick, "Quick Comp.");
        setUiTitle(quick, "Quick Comp.");
        quick.onClick = [this] { settings.quick = quick.getToggleState(); publish(); };
        controls.addAndMakeVisible(quick);
        earlier.onClick = [this] { move(-1); };
        later.onClick = [this] { move(1); };
        controls.addAndMakeVisible(earlier);
        controls.addAndMakeVisible(later);
        for (size_t i = 0; i < sliders.size(); ++i)
        {
            const auto& field = fields[i];
            Grid::styleLabel(labels[i], field.label);
            auto& slider = sliders[i];
            setUiTitle(slider, field.label);
            setUiTooltip(slider, field.hint);
            slider.setLookAndFeel(&look);
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 63, Grid::rowHeight);
            slider.setColour(juce::Slider::textBoxBackgroundColourId, background);
            slider.setColour(juce::Slider::textBoxOutlineColourId, grid);
            slider.setColour(juce::Slider::textBoxTextColourId, text);
            slider.setRange(field.low, field.high, field.step);
            slider.setTextValueSuffix(field.unit);
            slider.setPopupDisplayEnabled(true, true, nullptr);
            slider.onValueChange = [this, i] {
                settings[selected].parameters.*(fields[i].member) = static_cast<float>(sliders[i].getValue());
                if (changed) changed(settings);
            };
            controls.addAndMakeVisible(labels[i]);
            controls.addAndMakeVisible(slider);
        }
        page.layout = [this](juce::Rectangle<int> area) {
            chain.setBounds(area.removeFromTop(Grid::heightForRows(1)));
            area.removeFromTop(Grid::padding);
            controls.setBounds(area);
            layoutControls();
        };
        setSize(492, 2 * Grid::padding + SettingsPage::headerHeight + Grid::heightForRows(1) +
                     Grid::padding + Grid::heightForRows(1) + 3 * (captionHeight + Grid::rowHeight + Grid::padding));
        refresh();
    }

    ~DynamicsView() override
    {
        for (auto& slider : sliders) slider.setLookAndFeel(nullptr);
    }

    void resized() override { page.setBounds(getLocalBounds()); }
    std::function<void(DynamicsSettings)> changed;

private:
    int position() const
    {
        return static_cast<int>(std::find(settings.order.begin(), settings.order.end(), selected) - settings.order.begin());
    }

    void move(int step)
    {
        const auto from = position(), to = from + step;
        if (!juce::isPositiveAndBelow(to, static_cast<int>(settings.order.size()))) return;
        std::swap(settings.order[static_cast<size_t>(from)], settings.order[static_cast<size_t>(to)]);
        layoutControls();
        publish();
    }

    void publish()
    {
        refresh();
        if (changed) changed(settings);
    }

    void refresh()
    {
        for (const auto kind : DynamicsSettings::defaultOrder)
        {
            const auto slot = DynamicsSettings::index(kind);
            selectors[slot].setToggleState(kind == selected, juce::dontSendNotification);
            powers[slot].setToggleState(settings[kind].enabled, juce::dontSendNotification);
        }
        setUiCaption(processorName, DynamicsSettings::names[DynamicsSettings::index(selected)]);
        const auto compressor = selected == Kind::compressor;
        const auto limiter = selected == Kind::limiter;
        quick.setVisible(compressor);
        quick.setToggleState(settings.quick, juce::dontSendNotification);
        earlier.setEnabled(position() > 0);
        later.setEnabled(position() + 1 < static_cast<int>(settings.order.size()));
        const std::array applicable {true, compressor, !limiter, true, compressor};
        const auto detailed = settings[selected].enabled && (!compressor || !settings.quick);
        for (size_t i = 0; i < sliders.size(); ++i)
        {
            sliders[i].setValue(settings[selected].parameters.*(fields[i].member), juce::dontSendNotification);
            sliders[i].setEnabled(applicable[i] && detailed);
            labels[i].setEnabled(applicable[i] && detailed);
        }
    }

    void layoutControls()
    {
        auto orderRow = chain.contentBounds();
        for (size_t i = 0; i < settings.order.size(); ++i)
        {
            const auto remaining = static_cast<int>(settings.order.size() - i);
            auto cell = orderRow.removeFromLeft((orderRow.getWidth() - (remaining - 1) * Grid::padding) / remaining);
            orderRow.removeFromLeft(Grid::padding);
            const auto slot = DynamicsSettings::index(settings.order[i]);
            powers[slot].setBounds(cell.removeFromRight(Grid::rowHeight));
            cell.removeFromRight(channelButtonGap);
            selectors[slot].setBounds(cell);
        }
        auto area = controls.contentBounds();
        auto header = area.removeFromTop(Grid::rowHeight);
        later.setBounds(header.removeFromRight(Grid::rowHeight));
        header.removeFromRight(channelButtonGap);
        earlier.setBounds(header.removeFromRight(Grid::rowHeight));
        header.removeFromRight(Grid::padding);
        quick.setBounds(header.removeFromRight(134));
        processorName.setBounds(header);
        area.removeFromTop(Grid::padding);
        const auto place = [&](size_t index, juce::Rectangle<int> cell) {
            labels[index].setBounds(cell.removeFromTop(captionHeight));
            sliders[index].setBounds(cell);
        };
        for (size_t row = 0; row < 2; ++row)
        {
            auto fieldsRow = area.removeFromTop(captionHeight + Grid::rowHeight);
            place(row * 2, fieldsRow.removeFromLeft((fieldsRow.getWidth() - Grid::padding) / 2));
            place(row * 2 + 1, fieldsRow.withTrimmedLeft(Grid::padding));
            area.removeFromTop(Grid::padding);
        }
        place(4, area.removeFromTop(captionHeight + Grid::rowHeight).withWidth((area.getWidth() - Grid::padding) / 2));
    }

    static constexpr int captionHeight = 15;
    struct Field { const char* label; const char* hint; const char* unit; float DynamicsParameters::*member; double low, high, step; };
    static constexpr std::array<Field, 5> fields {{
        {"Threshold", "Set the level where processing starts.", " dB", &DynamicsParameters::threshold, -60, 0, 0.5},
        {"Ratio", "Set how strongly the compressor reduces peaks.", ":1", &DynamicsParameters::ratio, 1, 20, 0.1},
        {"Attack", "Set how quickly the effect reacts.", " ms", &DynamicsParameters::attack, 1, 150, 1},
        {"Release", "Set how quickly the effect lets go.", " ms", &DynamicsParameters::release, 5, 1000, 1},
        {"Makeup", "Raise the level after compression.", " dB", &DynamicsParameters::makeup, 0, 18, 0.5}
    }};
    DynamicsSettings settings;
    Kind selected = Kind::compressor;
    SettingsPage page {"Dynamics", "Enable and order the channel processors.", TrackBadge::effects, 0};
    SettingsPanel chain {"Processor order"}, controls {"Processor settings"};
    juce::Label processorName;
    juce::ToggleButton quick;
    std::array<juce::TextButton, DynamicsSettings::names.size()> selectors;
    std::array<TrackIcon, DynamicsSettings::names.size()> powers {{
        {TrackIcon::Kind::bypass, "Toggle gate", "Toggle gate"},
        {TrackIcon::Kind::bypass, "Toggle compressor", "Toggle compressor"},
        {TrackIcon::Kind::bypass, "Toggle limiter", "Toggle limiter"}
    }};
    TrackIcon earlier {TrackIcon::Kind::up, "Move earlier", "Move earlier"};
    TrackIcon later {TrackIcon::Kind::down, "Move later", "Move later"};
    FaderLook look;
    std::array<juce::Label, fields.size()> labels;
    std::array<ValueHintSlider, fields.size()> sliders;
    juce::TooltipWindow tooltips {this, 550};
};
}
