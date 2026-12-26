#pragma once

#include "TimelineControls.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class MergeTracksView final : public juce::Component
{
    using Grid = SettingsPanel;
public:
    MergeTracksView(const std::vector<Track>& tracks, const std::vector<juce::Uuid>& selected)
    {
        for (int index = 0; index < static_cast<int>(tracks.size()); ++index)
        {
            const auto& track = tracks[static_cast<size_t>(index)];
            if (track.isGroup) continue;
            auto button = std::make_unique<juce::ToggleButton>(juce::String(index + 1) + ". " + track.name);
            button->setTitle(button->getButtonText());
            button->setToggleState(std::find(selected.begin(), selected.end(), track.id) != selected.end(), juce::dontSendNotification);
            button->setColour(juce::ToggleButton::textColourId, text);
            button->onClick = [this] { update(); };
            list.addAndMakeVisible(*button);
            rows.emplace_back(track.id, std::move(button));
        }
        viewport.setViewedComponent(&list, false);
        viewport.setScrollBarsShown(true, false);
        choices.addAndMakeVisible(viewport);
        page.addAndMakeVisible(choices);
        setUiCaption(mute, "Mute source tracks");
        mute.setColour(juce::ToggleButton::textColourId, text);
        mute.setToggleState(true, juce::dontSendNotification);
        page.addAndMakeVisible(mute);
        page.layout = [this](juce::Rectangle<int> area) {
            mute.setBounds(area.removeFromBottom(Grid::rowHeight));
            choices.setBounds(area.withTrimmedBottom(Grid::padding));
            viewport.setBounds(choices.contentBounds());
            const auto height = static_cast<int>(rows.size()) * (Grid::rowHeight + Grid::padding) - Grid::padding;
            const auto width = viewport.getWidth() - (height > viewport.getHeight() ? viewport.getScrollBarThickness() : 0);
            list.setSize(std::max(0, width), std::max(0, height));
            auto items = list.getLocalBounds();
            for (auto& [id, control] : rows) control->setBounds(Grid::nextRow(items));
        };
        addAndMakeVisible(page);
        for (auto* button : {&cancel, &apply})
        {
            styleButton(*button);
            button->setWantsKeyboardFocus(true);
            addAndMakeVisible(*button);
        }
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        setUiTitle(apply, "Apply");
        cancel.onClick = [this] { close(); };
        apply.onClick = [this] {
            std::vector<juce::Uuid> ids;
            for (const auto& [id, item] : rows)
                if (item->getToggleState()) ids.push_back(id);
            if (onApply && ids.size() >= 2)
                onApply(ids, mute.getToggleState());
            close();
        };
        update();
        setSize(490, 360);
    }

    std::function<void(const std::vector<juce::Uuid>&, bool)> onApply;

    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + Grid::padding);
        layoutSettingsFooter(footer.withTrimmedBottom(Grid::padding).reduced(Grid::padding, 0), cancel, apply);
        page.setBounds(area);
    }

private:
    void close()
    {
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>()) window->exitModalState(0);
    }
    void update()
    {
        apply.setEnabled(std::count_if(rows.begin(), rows.end(), [](const auto& row) { return row.second->getToggleState(); }) >= 2);
    }

    SettingsPage page {"Merge tracks", "Render selected tracks into a new audio track.", TrackBadge::waveform, 5};
    SettingsPanel choices {"Source tracks"};
    juce::Component list;
    juce::Viewport viewport;
    std::vector<std::pair<juce::Uuid, std::unique_ptr<juce::ToggleButton>>> rows;
    juce::ToggleButton mute;
    juce::TextButton cancel {"Cancel"}, apply {"Apply"};
};
}
