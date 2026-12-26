#pragma once

#include "SoundToolViews.h"
#include "TransportControls.h"

namespace studio
{
class SceneLauncherView final : public SoundToolView, private juce::ListBoxModel, private juce::Timer
{
    using Grid = SettingsPanel;
    struct Entry { juce::String name; TimeRange range; };

public:
    explicit SceneLauncherView(const Arrangement& project)
        : SoundToolView("Scene launcher", "Launch named sections on a beat or bar and capture their order.",
                        TrackBadge::waveform, "Scenes")
    {
        makeLive();
        Grid::styleChoice(grid, "Launch timing");
        setUiTitle(grid, "Launch timing");
        localizeTiming(static_cast<int>(Session::SceneQuantize::bar));
        addRow(gridLabel, grid, "Launch timing");
        setUiCaption(repeat, "Loop launched sections");
        repeat.setColour(juce::ToggleButton::textColourId, text);
        repeat.setColour(juce::ToggleButton::tickColourId, accent);
        repeat.setToggleState(true, juce::dontSendNotification);
        panelContent.addAndMakeVisible(repeat);
        list.setModel(this);
        list.setRowHeight(Grid::rowHeight);
        list.setColour(juce::ListBox::backgroundColourId, background);
        panelContent.addAndMakeVisible(list);
        for (auto* button : {&capture, &stop, &launch})
        {
            setUiCaption(*button, button->getButtonText());
            panelContent.addAndMakeVisible(*button);
        }
        for (auto* button : {&append, &clear, &openClips})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
            panelContent.addAndMakeVisible(*button);
        }
        launch.onClick = [this] { launchSelected(); };
        stop.onClick = [this] { if (onStop) onStop(); refresh(); };
        capture.onClick = [this] { if (onCapture) onCapture(!statusSnapshot.recording); refresh(); };
        append.onClick = [this] { if (onAppend) showStatus(onAppend()); refresh(); };
        clear.onClick = [this] { if (onClear) onClear(); refresh(); };
        openClips.onClick = [this] { if (onShowClipLauncher) onShowClipLauncher(); };
        layout = [this](juce::Rectangle<int> area) {
            placeRow(area, gridLabel, grid);
            repeat.setBounds(Grid::nextRow(area));
            auto actions = area.removeFromBottom(Grid::rowHeight);
            clear.setBounds(actions.removeFromLeft(108));
            actions.removeFromLeft(Grid::padding);
            openClips.setBounds(actions.removeFromLeft(120));
            append.setBounds(actions.removeFromRight(142));
            area.removeFromBottom(Grid::padding);
            auto transport = area.removeFromBottom(TransportLayout::buttonHeight)
                .withSizeKeepingCentre(3 * TransportLayout::regularButton + 2 * TransportLayout::buttonGap, TransportLayout::buttonHeight);
            for (auto* button : {&capture, &stop, &launch})
            {
                button->setBounds(transport.removeFromLeft(TransportLayout::regularButton));
                transport.removeFromLeft(TransportLayout::buttonGap);
            }
            area.removeFromBottom(Grid::padding);
            list.setBounds(area);
        };
        update(project);
        constexpr auto controls = 3 * (Grid::rowHeight + Grid::padding) + TransportLayout::buttonHeight + Grid::padding;
        setPreferredContentSize(600, controls + 8 * Grid::rowHeight, controls + 2 * Grid::rowHeight);
        startTimerHz(8);
    }

    ~SceneLauncherView() override { list.setModel(nullptr); }

    void localize()
    {
        refreshUiTranslations(*this);
        localizeTiming(grid.getSelectedId() - 1);
        setStatus(message);
        frame.resized();
        list.repaint();
    }

    void update(const Arrangement& project)
    {
        if (revision == project.revision) return;
        const auto old = list.getSelectedRow();
        entries.clear();
        for (const auto& marker : project.markers)
            if (marker.end && *marker.end > marker.time)
                entries.push_back({marker.name, {marker.time, *marker.end}});
        std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.range.start < b.range.start; });
        revision = project.revision;
        list.updateContent();
        if (!entries.empty()) list.selectRow(std::clamp(old, 0, static_cast<int>(entries.size()) - 1));
        selectedRowsChanged(list.getSelectedRow());
    }

    void select(TimeRange range)
    {
        const auto found = std::find_if(entries.begin(), entries.end(), [range](const auto& item) { return item.range == range; });
        if (found != entries.end()) list.selectRow(static_cast<int>(found - entries.begin()));
    }

    std::optional<TimeRange> selectedRange() const
    {
        const auto row = list.getSelectedRow();
        return juce::isPositiveAndBelow(row, entries.size()) ? std::optional{entries[static_cast<size_t>(row)].range} : std::nullopt;
    }

    std::function<juce::String(TimeRange, Session::SceneQuantize, bool)> onLaunch;
    std::function<void()> onStop, onClear, onShowClipLauncher;
    std::function<void(bool)> onCapture;
    std::function<juce::String()> onAppend;
    std::function<Session::SceneLauncherState()> getState;

private:
    void timerCallback() override { if (isShowing()) refresh(); }

    void localizeTiming(int selected)
    {
        grid.clear(juce::dontSendNotification);
        configureChoice(grid, std::array{"Immediate", "Next beat", "Next bar"}, selected);
    }

    void showStatus(const juce::String& status)
    {
        message = status;
        setStatus(message);
    }

    void refresh()
    {
        if (getState) statusSnapshot = getState();
        if (capture.getToggleState() != statusSnapshot.recording)
        {
            capture.setToggleState(statusSnapshot.recording, juce::dontSendNotification);
            const auto label = statusSnapshot.recording ? "Stop scene capture" : "Capture scenes";
            setUiCaption(capture, label);
            setUiTitle(capture, label);
            setUiTooltip(capture, statusSnapshot.recording ? "Stop capturing launched sections."
                                                           : "Record the launched sections for the timeline.");
        }
        capture.setEnabled(!entries.empty());
        stop.setEnabled(statusSnapshot.playing.has_value() || statusSnapshot.queued.has_value() || statusSnapshot.recording);
        append.setEnabled(!statusSnapshot.playing && !statusSnapshot.queued && statusSnapshot.captured != 0);
        clear.setEnabled(statusSnapshot.captured != 0 || statusSnapshot.recording);
        list.repaint();
    }

    int getNumRows() override { return static_cast<int>(entries.size()); }
    void selectedRowsChanged(int row) override
    {
        launch.setEnabled(juce::isPositiveAndBelow(row, entries.size()));
        if (entries.empty()) showStatus("Name a ruler range to add a song section.");
    }
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { launchSelected(); }

    void launchSelected()
    {
        const auto range = selectedRange();
        if (!onLaunch || !range) return;
        const auto mode = static_cast<Session::SceneQuantize>(grid.getSelectedId() - 1);
        showStatus(onLaunch(*range, mode, repeat.getToggleState()));
        refresh();
    }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow(row, entries.size())) return;
        const auto& entry = entries[static_cast<size_t>(row)];
        const auto live = statusSnapshot.playing && *statusSnapshot.playing == entry.range;
        const auto pending = statusSnapshot.queued && *statusSnapshot.queued == entry.range;
        g.fillAll(live ? interfaceColours.active : selected ? panel.brighter(0.25f) : row % 2 == 0 ? background : panel);
        g.setColour(text);
        auto bounds = juce::Rectangle<int>(0, 0, width, height).reduced(Grid::padding, 0);
        if (live || pending)
        {
            const auto label = pending ? tr("Queued") : tr("Playing");
            g.setColour(pending ? juce::Colour(0xffdcb777) : accent);
            g.drawText(label, bounds.removeFromRight(100), juce::Justification::centredRight);
            bounds = bounds.withTrimmedRight(Grid::padding);
            g.setColour(text);
        }
        g.drawFittedText(entry.name, bounds, juce::Justification::centredLeft, 1);
    }

    std::vector<Entry> entries;
    juce::String message;
    uint64_t revision = std::numeric_limits<uint64_t>::max();
    Session::SceneLauncherState statusSnapshot;
    juce::ListBox list {"Scenes"};
    juce::ComboBox grid;
    juce::Label gridLabel;
    juce::ToggleButton repeat;
    TransportButton capture {TransportButton::Action::record, "Capture scenes", "Record the launched sections for the timeline."};
    TransportButton stop {TransportButton::Action::stop, "Stop", "Stop scene playback."};
    TransportButton launch {TransportButton::Action::play, "Launch scene", "Launch the selected scene."};
    juce::TextButton append {"Add to timeline"}, clear {"Clear capture"}, openClips {"Clip launcher..."};
};
}
