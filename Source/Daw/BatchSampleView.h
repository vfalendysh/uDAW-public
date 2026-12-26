#pragma once

#include "EditLockChecks.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class BatchSampleView final : public juce::Component, private juce::TableListBoxModel
{
    using Grid = SettingsPanel;
    using Scope = Session::BatchSampleScope;
    using Action = Session::BatchSampleAction;

public:
    BatchSampleView(juce::File file, Arrangement snapshot, int anchor, const std::vector<int>& selected, double rate)
        : project(std::move(snapshot)), workingRate(rate),
          selectedMatches(Session::batchSampleMatches(project, anchor, selected, Scope::selectedClips)),
          sourceMatches(Session::batchSampleMatches(project, anchor, selected, Scope::sameSourceOnTrack))
    {
        Grid::styleLabel(scopeLabel, "Match");
        Grid::styleLabel(actionLabel, "Action");
        Grid::styleLabel(sampleLabel, "Sample");
        Grid::styleLabel(sample, file.getFileName());
        setUiTooltip(sample, file.getFullPathName());
        Grid::styleLabel(policy, "Each clip starts at sample offset zero. Short audio is padded with silence.");
        Grid::styleLabel(status, "");
        Grid::styleChoice(scope, "Match");
        Grid::styleChoice(action, "Action");
        scope.setComponentID("batch-sample-scope");
        action.setComponentID("batch-sample-action");
        scope.addItem(tr("Selected clips"), 1);
        scope.addItem(tr("Same source on this track"), 2);
        scope.setSelectedId(1, juce::dontSendNotification);
        action.addItem(tr("New layer"), 1);
        action.addItem(tr("Replace in place"), 2);
        action.setItemEnabled(1, project.tracks.size() < 64);
        action.setSelectedId(project.tracks.size() < 64 ? 1 : 2, juce::dontSendNotification);
        scope.onChange = [this] {
            table.updateContent();
            table.scrollToEnsureRowIsOnscreen(0);
            updateStatus();
        };
        action.onChange = [this] { updateStatus(); };
        for (juce::Component* item : std::array<juce::Component*, 7>{
                 &scopeLabel, &scope, &actionLabel, &action, &sampleLabel, &sample, &policy})
            controls.addAndMakeVisible(*item);

        table.setComponentID("batch-sample-matches");
        setUiTitle(table, "Matching clips");
        table.setModel(this);
        table.setColour(juce::ListBox::backgroundColourId, background);
        table.setColour(juce::ListBox::outlineColourId, grid);
        table.setOutlineThickness(1);
        table.setRowHeight(Grid::rowHeight);
        auto& header = table.getHeader();
        constexpr auto columnFlags = juce::TableHeaderComponent::visible;
        header.addColumn(tr("Clip"), 1, 212, 64, -1, columnFlags);
        header.addColumn(tr("Track"), 2, 188, 64, -1, columnFlags);
        header.addColumn(tr("Start (samples)"), 3, 112, 112, 112, columnFlags);
        header.addColumn(tr("End (samples)"), 4, 112, 112, 112, columnFlags);
        header.setStretchToFitActive(true);
        preview.addAndMakeVisible(table);
        page.addAndMakeVisible(controls);
        page.addAndMakeVisible(preview);
        page.layout = [this](juce::Rectangle<int> area) {
            controls.setBounds(area.removeFromTop(Grid::heightForRows(4)));
            area.removeFromTop(Grid::padding);
            preview.setBounds(area);
            auto rows = controls.contentBounds();
            scope.setBounds(Grid::fieldBounds(Grid::nextRow(rows), scopeLabel));
            action.setBounds(Grid::fieldBounds(Grid::nextRow(rows), actionLabel));
            sample.setBounds(Grid::fieldBounds(Grid::nextRow(rows), sampleLabel));
            policy.setBounds(Grid::nextRow(rows));
            table.setBounds(preview.contentBounds());
            table.getHeader().resizeAllColumnsToFit(table.getWidth() - table.getVerticalScrollBar().getWidth() - 2);
        };

        for (auto* button : {&cancel, &apply})
        {
            setUiCaption(*button, button->getButtonText());
            setUiTitle(*button, button->getButtonText());
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        cancel.setComponentID("batch-sample-cancel");
        apply.setComponentID("batch-sample-apply");
        status.setComponentID("batch-sample-status");
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        cancel.onClick = [this] { close(); };
        apply.onClick = [this] {
            if (const auto error = submit(matches(), operation()); error.isNotEmpty())
                status.setText(tr(error), juce::dontSendNotification);
            else
                close();
        };
        addAndMakeVisible(page);
        addAndMakeVisible(status);
        table.updateContent();
        updateStatus();
        setSize(736, 504);
    }

    ~BatchSampleView() override { table.setModel(nullptr); }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds();
        auto footer = area.removeFromBottom(settingsFooterHeight + Grid::padding);
        status.setBounds(layoutSettingsFooter(footer.withTrimmedBottom(Grid::padding).reduced(Grid::padding, 0), cancel, apply));
        page.setBounds(area);
    }

    std::function<juce::String(const std::vector<int>&, Action)> submit;

private:
    const std::vector<int>& matches() const { return scope.getSelectedId() == 1 ? selectedMatches : sourceMatches; }
    Action operation() const { return action.getSelectedId() == 1 ? Action::newLayer : Action::replaceInPlace; }
    int getNumRows() override { return static_cast<int>(matches().size()); }

    void paintRowBackground(juce::Graphics& g, int row, int width, int height, bool selected) override
    {
        g.setColour(selected ? grid.brighter(0.25f) : row % 2 == 0 ? background : panel);
        g.fillRect(0, 0, width, height);
    }

    void paintCell(juce::Graphics& g, int row, int column, int width, int height, bool) override
    {
        if (!juce::isPositiveAndBelow(row, getNumRows())) return;
        const auto& clip = project.clips[static_cast<size_t>(matches()[static_cast<size_t>(row)])];
        juce::String value;
        switch (column)
        {
            case 1: value = clip.displayName(); break;
            case 2:
                value = project.tracks[static_cast<size_t>(clip.track)].name;
                if (clip.lane > 0) value += " / " + trf("Take {0}", {juce::String(clip.lane)});
                break;
            case 3: value = juce::String(static_cast<juce::int64>(std::llround(clip.start * workingRate))); break;
            case 4: value = juce::String(static_cast<juce::int64>(std::llround(clip.end() * workingRate))); break;
            default: return;
        }
        g.setColour(text);
        g.setFont(juce::FontOptions(13.f));
        g.drawFittedText(value, juce::Rectangle<int>(4, 0, width - 8, height),
                         column < 3 ? juce::Justification::centredLeft : juce::Justification::centredRight, 1);
    }

    void updateStatus()
    {
        const auto blocked = operation() == Action::replaceInPlace && std::any_of(matches().begin(), matches().end(), [&](int index) {
            const auto& clip = project.clips[static_cast<size_t>(index)];
            const auto& track = project.tracks[static_cast<size_t>(clip.track)];
            return track.frozen || !track.acceptsAudio() || lockedClip(project, clip, false);
        });
        apply.setEnabled(!matches().empty() && !blocked);
        status.setText(blocked ? tr("Unlock or unfreeze the matching clips to replace their audio.")
                               : trf("{0} matching clips", {juce::String(getNumRows())}), juce::dontSendNotification);
    }

    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->exitModalState(0);
    }

    const Arrangement project;
    const double workingRate;
    const std::vector<int> selectedMatches, sourceMatches;
    SettingsPage page {"Layer or replace sample", "Preview the clips and choose how to apply the sample.", TrackBadge::waveform, 5};
    Grid controls {"Batch settings"}, preview {"Matching clips"};
    juce::ComboBox scope, action;
    juce::Label scopeLabel, actionLabel, sampleLabel, sample, policy, status;
    juce::TableListBox table;
    juce::TextButton cancel {"Cancel"}, apply {"Apply"};
};
}
