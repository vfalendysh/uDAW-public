#pragma once

#include "ProjectRateChoice.h"
#include "WavDepthChoice.h"
#include "SongMetadataPanel.h"

namespace studio
{
class ProjectAudioPanel final : public juce::Component
{
    using Grid = SettingsPanel;

public:
    static constexpr int preferredHeight = Grid::heightForRows(5);

    ProjectAudioPanel(ProjectAudioRates rates, double playbackRate)
    {
        addAndMakeVisible(frame);
        prepareRateChoice(working, "Working rate", rates.working);
        prepareRateChoice(recording, "Recording rate", rates.recording);
        prepareWavDepthChoice(recordingBits, "Recording bit depth", rates.recordingBits);
        prepareRateChoice(exportRate, "Export rate", rates.exportRate, true);
        const std::array captions {"Working rate", "Recording rate", "Recording bit depth", "Export rate", "Playback device rate"};
        for (size_t i = 0; i < fields.size(); ++i)
        {
            Grid::styleLabel(labels[i], captions[i]);
            frame.addAndMakeVisible(labels[i]);
            frame.addAndMakeVisible(*fields[i]);
        }
        outputRate.setColour(juce::Label::textColourId, secondary);
        outputRate.setBorderSize({});
        outputRate.setText(playbackRate > 0 ? ProjectAudioRates::label(playbackRate) : tr("Unavailable"),
                           juce::dontSendNotification);
    }

    ProjectAudioRates values() const
    {
        return {selectedRate(working), selectedRate(recording), selectedRate(exportRate), recordingBits.getSelectedId()};
    }

    void resized() override
    {
        frame.setBounds(getLocalBounds());
        auto rows = frame.contentBounds();
        for (size_t i = 0; i < fields.size(); ++i)
            fields[i]->setBounds(Grid::fieldBounds(Grid::nextRow(rows), labels[i]));
    }

private:
    SettingsPanel frame {"Audio"};
    juce::ComboBox working, recording, recordingBits, exportRate;
    juce::Label outputRate;
    std::array<juce::Label, 5> labels;
    const std::array<juce::Component*, 5> fields {&working, &recording, &recordingBits, &exportRate, &outputRate};
};

class ProjectMemoPanel final : public juce::Component
{
public:
    static constexpr int preferredHeight = SettingsPanel::heightForRows(1) - SettingsPanel::rowHeight + 112;

    explicit ProjectMemoPanel(const juce::String& initialMemo = {})
    {
        addAndMakeVisible(frame);
        memo.setMultiLine(true);
        memo.setReturnKeyStartsNewLine(true);
        memo.setScrollbarsShown(true);
        memo.setInputRestrictions(4096);
        memo.setTitle(tr("Project memo"));
        memo.setText(initialMemo, false);
        frame.addAndMakeVisible(memo);
    }

    juce::String value() const { return memo.getText(); }

    void resized() override
    {
        frame.setBounds(getLocalBounds());
        memo.setBounds(frame.contentBounds());
    }

private:
    SettingsPanel frame {"Project memo"};
    SettingsTextEditor memo;
};

class ProjectSettingsView final : public juce::Component
{
    using Grid = SettingsPanel;
    static constexpr int historyHeight = Grid::heightForRows(1);
    static constexpr int panelsHeight = ProjectAudioPanel::preferredHeight + ProjectMemoPanel::preferredHeight +
                                        historyHeight + Grid::heightForRows(1) + 3 * Grid::padding;

public:
    ProjectSettingsView(const juce::String& initialMemo, const SongMetadata& initialMetadata, bool hasHistory,
                        ProjectAudioRates rates, double playbackRate) : audio(rates, playbackRate), notes(initialMemo), metadata(initialMetadata)
    {
        styleSettingsTabs(tabs);
        tabs.addTab(tr("General"), panel, &page, false);
        tabs.addTab(tr("Metadata"), panel, &metadataPage, false);
        addAndMakeVisible(tabs);
        metadataPage.addAndMakeVisible(metadata);
        metadataPage.layout = [this](juce::Rectangle<int> area) {
            metadata.setBounds(area.removeFromTop(SongMetadataPanel::preferredHeight));
        };
        content.setViewedComponent(&panels, false);
        content.setScrollBarsShown(true, false);
        page.addAndMakeVisible(content);
        panels.addAndMakeVisible(audio);
        panels.addAndMakeVisible(notes);
        panels.addAndMakeVisible(keyPanel);
        Grid::styleChoice(root, "Project key");
        Grid::styleChoice(scale, "Scale");
        root.addItem(tr("Unspecified"), 1);
        root.addItem(tr("Detect automatically"), 2);
        for (int i = 0; i < 12; ++i)
            root.addItem(juce::MidiMessage::getMidiNoteName(60 + i, true, false, 4), 3 + i);
        int id = 0;
        for (auto name : MusicalKey::names) scale.addItem(tr(name), ++id);
        root.setSelectedId(initialMetadata.detectKey ? 2 : initialMetadata.projectKey.root < 0 ? 1 :
                           initialMetadata.projectKey.root + 3, juce::dontSendNotification);
        scale.setSelectedId(initialMetadata.projectKey.scale + 1, juce::dontSendNotification);
        root.onChange = [this] { scale.setEnabled(root.getSelectedId() >= 3); };
        root.onChange();
        keyPanel.addAndMakeVisible(root);
        keyPanel.addAndMakeVisible(scale);
        panels.addAndMakeVisible(history);
        clear.setColour(juce::ToggleButton::textColourId, text);
        clear.setColour(juce::ToggleButton::tickColourId, accent);
        setUiCaption(clear, "Clear undo and redo history");
        clear.setEnabled(hasHistory);
        history.addAndMakeVisible(clear);
        page.layout = [this](juce::Rectangle<int> area) { layoutPanels(area); };

        for (auto* button : {&cancel, &apply})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        cancel.onClick = [this] { close(); };
        apply.onClick = [this] {
            auto info = metadata.values();
            info.detectKey = root.getSelectedId() == 2;
            if (root.getSelectedId() >= 3) info.projectKey = {root.getSelectedId() - 3, scale.getSelectedItemIndex()};
            if (onApply) onApply(notes.value(), clear.getToggleState(), audio.values(), std::move(info));
            close();
        };
        setSize(570, settingsDialogHeight(tabs, std::max(panelsHeight, SongMetadataPanel::preferredHeight)));
    }

    std::function<void(const juce::String&, bool, ProjectAudioRates, SongMetadata)> onApply;

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(Grid::padding);
        layoutSettingsFooter(area.removeFromBottom(settingsFooterHeight), cancel, apply);
        tabs.setBounds(area.withTrimmedBottom(Grid::padding));
    }

private:
    void layoutPanels(juce::Rectangle<int> area)
    {
        content.setBounds(area);
        const auto gutter = area.getHeight() < panelsHeight ? content.getScrollBarThickness() : 0;
        panels.setSize(std::max(0, area.getWidth() - gutter), panelsHeight);
        auto rows = panels.getLocalBounds();
        audio.setBounds(rows.removeFromTop(ProjectAudioPanel::preferredHeight));
        rows.removeFromTop(Grid::padding);
        keyPanel.setBounds(rows.removeFromTop(Grid::heightForRows(1)));
        auto fields = keyPanel.contentBounds();
        root.setBounds(Grid::nextColumn(fields, 2));
        scale.setBounds(fields);
        rows.removeFromTop(Grid::padding);
        notes.setBounds(rows.removeFromTop(ProjectMemoPanel::preferredHeight));
        rows.removeFromTop(Grid::padding);
        history.setBounds(rows);
        clear.setBounds(history.contentBounds());
    }

    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState(0);
    }

    SettingsPage page {"Project settings", "Set audio rates and manage this project's notes and edit history.", TrackBadge::waveform, 4};
    ProjectAudioPanel audio;
    ProjectMemoPanel notes;
    SettingsPanel keyPanel {"Project key and scale"};
    juce::ComboBox root, scale;
    SettingsPanel history {"Edit history"};
    juce::Component panels;
    juce::Viewport content;
    juce::ToggleButton clear;
    juce::TextButton cancel {tr("Cancel")}, apply {tr("Apply")};
    SettingsPage metadataPage {"Project metadata", "Save song information with the project for future exports.", TrackBadge::sample, 7};
    SongMetadataPanel metadata;
    juce::TabbedComponent tabs {juce::TabbedButtonBar::TabsAtTop};
};
}
