#pragma once

#include "SoundToolViews.h"

namespace studio
{
class SongSectionsView final : public SoundToolView, private juce::ListBoxModel
{
public:
    explicit SongSectionsView(const Arrangement& project)
        : SoundToolView("Song sections", "Arrange named sections and jump to their place on the timeline.",
                        TrackBadge::waveform, "Arrangement")
    {
        makeLive();
        panelContent.addAndMakeVisible(list);
        list.setModel(this);
        list.setRowHeight(SettingsPanel::rowHeight);
        list.setColour(juce::ListBox::backgroundColourId, background);
        for (auto* button : {&earlier, &later, &jump, &duplicate})
        {
            setUiTitle(*button, button->getButtonText());
            styleButton(*button);
            button->setWantsKeyboardFocus(true);
            panelContent.addAndMakeVisible(*button);
        }
        setUiTitle(scene, "Open as scene");
        setUiCaption(scene, "Open as scene");
        styleButton(scene);
        panelContent.addAndMakeVisible(scene);
        scene.onClick = [this] {
            const auto row = list.getSelectedRow();
            if (openScene && juce::isPositiveAndBelow(row, entries.size()))
                openScene(entries[static_cast<size_t>(row)].span);
        };
        earlier.onClick = [this] { moveBy(-1); };
        later.onClick = [this] { moveBy(1); };
        jump.onClick = [this] { gotoSection(false); };
        duplicate.onClick = [this] {
            const auto row = list.getSelectedRow();
            if (duplicateSection && juce::isPositiveAndBelow(row, static_cast<int>(entries.size())))
                duplicateSection(entries[static_cast<size_t>(row)].markerIndex);
        };
        layout = [this](juce::Rectangle<int> area) {
            auto buttons = area.removeFromBottom(SettingsPanel::rowHeight);
            area.removeFromBottom(SettingsPanel::padding);
            list.setBounds(area);
            for (auto* button : {&earlier, &later, &jump, &duplicate})
            {
                button->setBounds(buttons.removeFromLeft(button == &duplicate ? 140 : 104));
                buttons.removeFromLeft(SettingsPanel::padding);
            }
            scene.setBounds(buttons);
        };
        update(project);
        constexpr auto actionHeight = SettingsPanel::rowHeight + SettingsPanel::padding;
        setPreferredContentSize(700, actionHeight + 8 * SettingsPanel::rowHeight, actionHeight + SettingsPanel::rowHeight);
    }

    ~SongSectionsView() override { list.setModel(nullptr); }

    void update(const Arrangement& project, int selected = -1)
    {
        if (selected < 0 && revision == project.revision) return;
        if (selected < 0) selected = list.getSelectedRow();
        revision = project.revision;
        timing.update(project.timing());
        entries.clear();
        for (size_t index = 0; index < project.markers.size(); ++index)
            if (const auto& marker = project.markers[index]; marker.end)
                entries.push_back({static_cast<int>(index), marker.name, {marker.time, *marker.end}});
        std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.span.start < b.span.start; });
        list.updateContent();
        if (!entries.empty()) list.selectRow(std::clamp(selected, 0, static_cast<int>(entries.size()) - 1));
        setStatus(entries.empty() ? "Name a ruler range to add a song section." : "");
        selectedRowsChanged(list.getSelectedRow());
        list.repaint();
    }

    std::function<void(TimeRange, bool play)> seek;
    std::function<void(int from, int to, int row)> moveSection;
    std::function<void(int)> duplicateSection;
    std::function<void(TimeRange)> openScene;

private:
    struct Entry { int markerIndex; juce::String name; TimeRange span; };

    int getNumRows() override { return static_cast<int>(entries.size()); }
    void selectedRowsChanged(int row) override
    {
        const auto selected = juce::isPositiveAndBelow(row, static_cast<int>(entries.size()));
        earlier.setEnabled(selected && row > 0);
        later.setEnabled(selected && row + 1 < static_cast<int>(entries.size()));
        jump.setEnabled(selected);
        duplicate.setEnabled(selected);
        scene.setEnabled(selected);
    }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow(row, static_cast<int>(entries.size()))) return;
        const auto& entry = entries[static_cast<size_t>(row)];
        g.fillAll(selected ? interfaceColours.active : row % 2 == 0 ? background : panel);
        g.setColour(text);
        constexpr auto pad = SettingsPanel::padding;
        g.drawFittedText(entry.name, pad, 0, std::max(1, width - 160), height, juce::Justification::centredLeft, 1);
        const auto startBar = timing.map().barAtTime(entry.span.start);
        const auto endBar = timing.map().barAtTime(entry.span.end);
        g.setColour(secondary);
        g.drawText(tr("Bars") + " " + juce::String(startBar, 2) + " - " + juce::String(endBar, 2),
                   width - 136 - pad, 0, 136, height, juce::Justification::centredRight);
    }
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { gotoSection(true); }

    void gotoSection(bool play)
    {
        const auto row = list.getSelectedRow();
        if (seek && juce::isPositiveAndBelow(row, static_cast<int>(entries.size()))) seek(entries[static_cast<size_t>(row)].span, play);
    }
    void moveBy(int direction)
    {
        const auto row = list.getSelectedRow();
        const auto target = row + direction;
        if (moveSection && juce::isPositiveAndBelow(row, static_cast<int>(entries.size())) &&
            juce::isPositiveAndBelow(target, static_cast<int>(entries.size())))
            moveSection(entries[static_cast<size_t>(row)].markerIndex, entries[static_cast<size_t>(target)].markerIndex, target);
    }

    TempoDisplay timing;
    uint64_t revision = std::numeric_limits<uint64_t>::max();
    std::vector<Entry> entries;
    juce::ListBox list {"Song sections"};
    juce::TextButton earlier {"Move earlier"}, later {"Move later"}, jump {"Go to section"}, duplicate {"Duplicate at playhead"}, scene {"Open as scene"};
};
}
