#pragma once

#include "SoundToolViews.h"

namespace studio
{
class LinkedTracksView final : public SoundToolView
{
public:
    LinkedTracksView(const std::vector<Track>& tracks, int selected)
        : SoundToolView("Linked editing", "Choose audio tracks that should be edited together.",
                        TrackBadge::waveform, "Audio tracks")
    {
        const auto group = tracks[static_cast<size_t>(selected)].editGroup;
        for (int i = 0; i < static_cast<int>(tracks.size()); ++i)
        {
            const auto& track = tracks[static_cast<size_t>(i)];
            if (!track.acceptsAudio()) continue;
            auto control = std::make_unique<juce::ToggleButton>(juce::String(i + 1) + ". " + track.name);
            control->setToggleState(i == selected || (!group.isNull() && track.editGroup == group), juce::dontSendNotification);
            control->setColour(juce::ToggleButton::textColourId, text);
            control->setColour(juce::ToggleButton::tickColourId, accent);
            list.addAndMakeVisible(*control);
            rows.emplace_back(track.id, std::move(control));
        }
        viewport.setViewedComponent(&list, false);
        viewport.setScrollBarsShown(true, false);
        panelContent.addAndMakeVisible(viewport);
        layout = [this](juce::Rectangle<int> area) {
            viewport.setBounds(area);
            const auto height = SettingsPanel::rowHeight * static_cast<int>(rows.size()) +
                SettingsPanel::padding * std::max(0, static_cast<int>(rows.size()) - 1);
            const auto width = area.getWidth() - (height > area.getHeight() ? viewport.getScrollBarThickness() : 0);
            list.setSize(std::max(0, width), height);
            auto bounds = list.getLocalBounds();
            for (auto& row : rows) row.second->setBounds(SettingsPanel::nextRow(bounds));
        };
        apply = [this] {
            std::vector<juce::Uuid> selectedTracks;
            for (const auto& [id, control] : rows)
                if (control->getToggleState()) selectedTracks.push_back(id);
            return onApply && onApply(selectedTracks);
        };
        setPreferredSize(505, 400);
    }

    std::function<bool(const std::vector<juce::Uuid>&)> onApply;

private:
    juce::Component list;
    juce::Viewport viewport;
    std::vector<std::pair<juce::Uuid, std::unique_ptr<juce::ToggleButton>>> rows;
};
}
