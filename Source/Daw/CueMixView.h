#pragma once

#include "TimelineControls.h"
#include "MonitorView.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class CueMixView final : public juce::Component
{
    using Grid = SettingsPanel;
    class MixPage
    {
        struct Row
        {
            int track;
            juce::Label name;
            ValueHintSlider level, pan;
        };
    public:
        MixPage(const char* title, const std::vector<Track>& tracks, size_t bus, float overall, juce::String output)
            : page(title, "Set an independent headphone mix from the channel strips.", TrackBadge::headphones, 2)
        {
            Grid::styleLabel(outputLabel, "Output pair");
            Grid::styleLabel(destination, {});
            updateOutput(output);
            Grid::styleLabel(masterLabel, "Cue master (%)");
            configure(master, false, overall * 100, "Cue master (%)");
            for (auto* item : std::array<juce::Component*, 4>{&outputLabel, &destination, &masterLabel, &master})
                settings.addAndMakeVisible(*item);
            Grid::styleLabel(trackLabel, "Source track");
            Grid::styleLabel(levelLabel, "Cue level (%)");
            Grid::styleLabel(panLabel, "Cue balance");
            for (auto* item : {&trackLabel, &levelLabel, &panLabel}) sends.addAndMakeVisible(*item);
            scroll.setViewedComponent(&list, false);
            scroll.setScrollBarsShown(true, false);
            sends.addAndMakeVisible(scroll);
            page.addAndMakeVisible(settings);
            page.addAndMakeVisible(sends);
            for (size_t index = 0; index < tracks.size(); ++index)
            {
                const auto& entry = tracks[index];
                if (entry.isGroup) continue;
                auto row = std::make_unique<Row>();
                row->track = static_cast<int>(index);
                Grid::styleLabel(row->name, {});
                row->name.setText(entry.name, juce::dontSendNotification);
                row->name.setTooltip(entry.name);
                configure(row->level, false, entry.cueSends[bus].level * 100, entry.name + " / " + tr("Cue level (%)"));
                configure(row->pan, true, entry.cueSends[bus].pan * 100, entry.name + " / " + tr("Cue balance"));
                list.addAndMakeVisible(row->name);
                list.addAndMakeVisible(row->level);
                list.addAndMakeVisible(row->pan);
                rows.push_back(std::move(row));
            }
            page.layout = [this](juce::Rectangle<int> area) {
                settings.setBounds(area.removeFromTop(Grid::heightForRows(2)));
                auto fields = settings.contentBounds();
                destination.setBounds(Grid::fieldBounds(Grid::nextRow(fields), outputLabel));
                master.setBounds(Grid::fieldBounds(Grid::nextRow(fields), masterLabel));
                area.removeFromTop(Grid::padding);
                sends.setBounds(area);
                auto body = sends.contentBounds();
                auto labels = Grid::nextRow(body);
                const auto height = std::max(0, static_cast<int>(rows.size()) * (Grid::rowHeight + Grid::padding) - Grid::padding);
                if (height > body.getHeight()) labels.removeFromRight(scroll.getScrollBarThickness());
                place(labels, trackLabel, levelLabel, panLabel);
                layoutSettingsScroll(scroll, list, body, height);
                auto tracksArea = list.getLocalBounds();
                for (auto& row : rows) place(Grid::nextRow(tracksArea), row->name, row->level, row->pan);
            };
        }

        void updateOutput(const juce::String& output)
        {
            destination.setText(output, juce::dontSendNotification);
            destination.setTooltip(output);
        }

        float read(std::vector<Track>& tracks, size_t bus) const
        {
            for (const auto& row : rows)
                tracks[static_cast<size_t>(row->track)].cueSends[bus] = {
                    static_cast<float>(row->level.getValue() / 100), static_cast<float>(row->pan.getValue() / 100)};
            return static_cast<float>(master.getValue() / 100);
        }

        SettingsPage page;

    private:
        static void place(juce::Rectangle<int> space, juce::Component& name, juce::Component& level, juce::Component& pan)
        {
            name.setBounds(space.removeFromLeft(Grid::labelWidth));
            space.removeFromLeft(Grid::padding);
            level.setBounds(space.removeFromLeft(std::max(0, (space.getWidth() - Grid::padding) / 2)));
            space.removeFromLeft(Grid::padding);
            pan.setBounds(space);
        }

        void configure(ValueHintSlider& slider, bool bipolar, double value, const juce::String& label)
        {
            slider.setLookAndFeel(&look);
            slider.setTitle(label);
            slider.setTooltip(label);
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 52, Grid::rowHeight);
            slider.setColour(juce::Slider::textBoxTextColourId, text);
            slider.setColour(juce::Slider::textBoxOutlineColourId, grid);
            slider.setColour(juce::Slider::textBoxBackgroundColourId, background);
            slider.setRange(bipolar ? -100 : 0, 100, 1);
            slider.setValue(value, juce::dontSendNotification);
        }

        Grid settings {"Output"}, sends {"Cue sends"};
        juce::Label masterLabel, outputLabel, destination, trackLabel, levelLabel, panLabel;
        FaderLook look;
        ValueHintSlider master;
        juce::Component list;
        juce::Viewport scroll;
        std::vector<std::unique_ptr<Row>> rows;
    };

public:
    CueMixView(const Arrangement& project, const std::array<juce::String, CueSend::pairCount>& outputs)
        : draft(project.tracks), a("Cue A", draft, 0, project.cueMasters[0], outputs[0]),
          b("Cue B", draft, 1, project.cueMasters[1], outputs[1])
    {
        styleSettingsTabs(tabs);
        tabs.addTab(tr("Monitor"), panel, &monitor.page, false);
        tabs.addTab(tr("Cue A"), panel, &a.page, false);
        tabs.addTab(tr("Cue B"), panel, &b.page, false);
        addAndMakeVisible(tabs);
        for (auto* button : {&cancel, &apply})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            addAndMakeVisible(*button);
        }
        addAndMakeVisible(message);
        message.setColour(juce::Label::textColourId, secondary);
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        cancel.onClick = [this] { close(); };
        apply.onClick = [this] {
            const CueMasters masters {a.read(draft, 0), b.read(draft, 1)};
            if (onApply && onApply(draft, masters)) close();
            else message.setText(tr("The project changed. Reopen Cue Mixes to try again."), juce::dontSendNotification);
        };
        setSize(610, settingsDialogHeight(tabs, Grid::heightForRows(2) + Grid::padding + Grid::heightForRows(7)));
    }

    void resized() override
    {
        auto bounds = getLocalBounds().reduced(Grid::padding);
        message.setBounds(layoutSettingsFooter(bounds.removeFromBottom(settingsFooterHeight), cancel, apply));
        tabs.setBounds(bounds.withTrimmedBottom(Grid::padding));
    }
    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    std::function<bool(std::span<const Track>, CueMasters)> onApply;
    MonitorView monitor;

    void updateCueOutputs(const std::array<juce::String, CueSend::pairCount>& outputs)
    {
        a.updateOutput(outputs[0]);
        b.updateOutput(outputs[1]);
    }

private:
    void close()
    {
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->exitModalState(0);
    }
    std::vector<Track> draft;
    MixPage a, b;
    juce::Label message;
    juce::TextButton cancel {tr("Cancel")}, apply {tr("Apply")};
    juce::TabbedComponent tabs {juce::TabbedButtonBar::TabsAtTop};
};
}
