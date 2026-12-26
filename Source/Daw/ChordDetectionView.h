#pragma once

#include "TimelineControls.h"
#include "ChordDetection.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class ChordDetectionView final : public juce::Component, private juce::ListBoxModel
{
    using Grid = SettingsPanel;
public:
    ChordDetectionView(std::vector<std::pair<juce::Uuid, juce::String>> sources, const juce::Uuid& preferred,
                       TimeRange ruler, TempoDisplay map)
        : tracks(std::move(sources)), range(ruler), timing(std::move(map))
    {
        Grid::styleLabel(trackLabel, "Audio track");
        Grid::styleLabel(intervalLabel, "Detection interval");
        Grid::styleChoice(track, "Audio track");
        Grid::styleChoice(interval, "Detection interval");
        auto initial = 1;
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            const auto id = static_cast<int>(i + 1);
            track.addItem(tracks[i].second, id);
            if (tracks[i].first == preferred) initial = id;
        }
        track.setSelectedId(initial, juce::dontSendNotification);
        interval.addItem(tr("One beat"), 1);
        interval.addItem(tr("Two beats"), 2);
        interval.addItem(tr("Four beats"), 4);
        interval.setSelectedId(1, juce::dontSendNotification);
        setUiCaption(useRange, "Use ruler selection");
        useRange.setColour(juce::ToggleButton::textColourId, text);
        useRange.setColour(juce::ToggleButton::tickColourId, accent);
        useRange.setEnabled(range.valid());
        useRange.setToggleState(range.valid(), juce::dontSendNotification);
        track.onChange = interval.onChange = useRange.onClick = [this] { clear(); };

        list.setModel(this);
        list.setColour(juce::ListBox::backgroundColourId, background);
        list.setRowHeight(Grid::rowHeight);
        setUiTitle(list, "Detected chords");
        Grid::styleLabel(barLabel, "Position");
        Grid::styleLabel(chordLabel, "Chord");
        Grid::styleLabel(confidenceLabel, "Match confidence");
        for (auto* control : std::array<juce::Component*, 4>{&barLabel, &chordLabel, &confidenceLabel, &list})
            preview.addAndMakeVisible(*control);
        for (auto* child : std::array<juce::Component*, 6>{&trackLabel, &track, &intervalLabel, &interval, &useRange, &analyse})
            source.addAndMakeVisible(*child);
        page.addAndMakeVisible(source);
        page.addAndMakeVisible(preview);
        styleSettingsTabs(tabs);
        tabs.addTab(tr("Chords"), panel, &page, false);
        addAndMakeVisible(tabs);

        page.layout = [this](juce::Rectangle<int> area) {
            source.setBounds(area.removeFromTop(Grid::heightForRows(3)));
            auto fields = source.contentBounds();
            track.setBounds(Grid::fieldBounds(Grid::nextRow(fields), trackLabel));
            auto row = Grid::fieldBounds(Grid::nextRow(fields), intervalLabel);
            analyse.setBounds(row.removeFromRight(108));
            interval.setBounds(row.withTrimmedRight(Grid::padding));
            useRange.setBounds(Grid::nextRow(fields));

            area.removeFromTop(Grid::padding);
            preview.setBounds(area);
            auto result = preview.contentBounds();
            auto header = Grid::nextRow(result);
            barLabel.setBounds(header.removeFromLeft(positionWidth));
            confidenceLabel.setBounds(header.removeFromRight(confidenceWidth));
            chordLabel.setBounds(header);
            list.setBounds(result);
        };
        for (auto* button : {&analyse, &cancel, &apply})
        {
            styleButton(*button);
            setUiTitle(*button, button->getButtonText());
        }
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        status.setColour(juce::Label::textColourId, secondary);
        addAndMakeVisible(status);
        addAndMakeVisible(cancel);
        addAndMakeVisible(apply);
        cancel.onClick = [this] { close(); };
        analyse.onClick = [this] {
            const auto index = track.getSelectedId() - 1;
            if (!onAnalyse || !juce::isPositiveAndBelow(index, static_cast<int>(tracks.size()))) return;
            clear();
            analysing = std::make_shared<std::atomic<bool>>(false);
            analyse.setEnabled(false);
            status.setText(tr("Analysing audio..."), juce::dontSendNotification);
            onAnalyse(tracks[static_cast<size_t>(index)].first, useRange.getToggleState() ? range : TimeRange{},
                       interval.getSelectedId(), analysing);
        };
        apply.onClick = [this] {
            if (!onApply || analysis.chords.empty()) return;
            std::vector<ChordEvent> chords;
            for (const auto& row : analysis.chords) chords.push_back(row.chord);
            const auto error = onApply(analysis.range, std::move(chords));
            if (error.isEmpty()) close();
            else status.setText(tr(error), juce::dontSendNotification);
        };
        clear();
        setSize(690, settingsDialogHeight(tabs, Grid::heightForRows(3) + Grid::padding + Grid::heightForRows(8)));
    }

    ~ChordDetectionView() override
    {
        if (analysing) analysing->store(true, std::memory_order_relaxed);
        list.setModel(nullptr);
    }

    void completed(ChordAnalysis result, const std::shared_ptr<std::atomic<bool>>& request)
    {
        if (request != analysing || !isShowing()) return;
        analysing.reset();
        analyse.setEnabled(true);
        analysis = std::move(result);
        list.updateContent();
        list.repaint();
        apply.setEnabled(analysis.error.isEmpty() && !analysis.chords.empty());
        status.setText(analysis.error.isEmpty() ? tr("Review the detected chords before applying.") : tr(analysis.error),
                       juce::dontSendNotification);
    }
    void paint(juce::Graphics& g) override { g.fillAll(panel); }
    void resized() override
    {
        auto area = getLocalBounds().reduced(Grid::padding);
        status.setBounds(layoutSettingsFooter(area.removeFromBottom(settingsFooterHeight), cancel, apply));
        tabs.setBounds(area.withTrimmedBottom(Grid::padding));
    }

    std::function<void(const juce::Uuid&, TimeRange, int, std::shared_ptr<std::atomic<bool>>)> onAnalyse;
    std::function<juce::String(TimeRange, std::vector<ChordEvent>)> onApply;

private:
    void clear()
    {
        if (analysing) analysing->store(true, std::memory_order_relaxed);
        analysing.reset();
        analysis = {};
        analyse.setEnabled(!tracks.empty());
        apply.setEnabled(false);
        status.setText({}, juce::dontSendNotification);
        list.updateContent();
        list.repaint();
    }
    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->exitModalState(0);
    }
    int getNumRows() override { return static_cast<int>(analysis.chords.size()); }
    juce::String getNameForRow(int index) override
    {
        if (!juce::isPositiveAndBelow(index, getNumRows())) return {};
        const auto& item = analysis.chords[static_cast<size_t>(index)];
        return position(item.chord.beat) + " " + item.chord.label();
    }
    void paintListBoxItem(int index, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow(index, getNumRows())) return;
        if (selected) g.fillAll(interfaceColours.active);
        else if (index % 2 != 0) g.fillAll(panel);
        auto row = juce::Rectangle<int>(0, 0, width, height).reduced(Grid::checkboxInset, 0);
        const auto& item = analysis.chords[static_cast<size_t>(index)];
        g.setColour(secondary);
        g.drawText(position(item.chord.beat), row.removeFromLeft(positionWidth), juce::Justification::centredLeft);
        auto confidence = row.removeFromRight(confidenceWidth);
        g.setColour(text);
        g.drawText(item.chord.label(), row, juce::Justification::centredLeft);
        if (item.chord.quality != ChordEvent::noChord)
        {
            g.setColour(item.confidence < 0.55f ? red : secondary);
            g.drawText(juce::String(juce::roundToInt(item.confidence * 100)) + "%", confidence, juce::Justification::centredLeft);
        }
    }
    juce::String position(double quarter) const
    {
        const auto map = timing.map();
        const auto time = map.timeAtQuarter(quarter);
        const auto bar = std::floor(map.barAtQuarter(quarter) + 1.0e-8);
        const auto beat = 1 + (quarter - map.quarterAtBar(bar)) * map.atTime(time + 1.0e-6).meter.denominator / 4;
        return juce::String(static_cast<int>(bar)) + "." + juce::String(juce::roundToInt(beat)) + "  " + elapsedTimeText(time);
    }
    static constexpr int positionWidth = 155, confidenceWidth = 135;
    std::vector<std::pair<juce::Uuid, juce::String>> tracks;
    TimeRange range;
    TempoDisplay timing;
    ChordAnalysis analysis;
    std::shared_ptr<std::atomic<bool>> analysing;
    SettingsPage page {"Detect chords from audio", "Use an audio track to suggest a Chord Track progression.", TrackBadge::waveform, 4};
    Grid source {"Source"}, preview {"Detected chords"};
    juce::ComboBox track, interval;
    juce::ToggleButton useRange;
    juce::ListBox list;
    juce::Label trackLabel, intervalLabel, barLabel, chordLabel, confidenceLabel, status;
    juce::TextButton analyse {tr("Analyse")}, cancel {tr("Cancel")}, apply {tr("Apply")};
    juce::TabbedComponent tabs {juce::TabbedButtonBar::TabsAtTop};
};
}
