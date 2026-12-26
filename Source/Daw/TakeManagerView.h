#pragma once

#include "SoundToolViews.h"

namespace studio
{
struct ManagedTake
{
    int index = -1, lane = 0;
    juce::Uuid midi = juce::Uuid::null();
    juce::String name;
    TimeRange range;
    bool editable = true, removable = true, starred = false;
};

class TakeManagerView final : public SoundToolView, private juce::ListBoxModel
{
public:
    TakeManagerView(const juce::String& track, TimeRange selection)
        : SoundToolView("Manage takes", "Compare recorded passes and use the best parts in the main lane.",
                        TrackBadge::waveform, "Recorded takes"), phrase(selection)
    {
        makeLive();
        list.setModel(this);
        list.setRowHeight(SettingsPanel::rowHeight);
        list.setColour(juce::ListBox::backgroundColourId, background);
        list.setColour(juce::ListBox::outlineColourId, grid);
        list.setOutlineThickness(1);
        setUiTitle(list, "Recorded takes");
        panelContent.addAndMakeVisible(list);
        setUiTitle(name, "Take name");
        name.setInputRestrictions(120);
        addRow(nameLabel, name, "Take name");
        trackLabel.setText(track, juce::dontSendNotification);
        trackLabel.setColour(juce::Label::textColourId, text);
        panelContent.addAndMakeVisible(trackLabel);
        phraseLabel.setColour(juce::Label::textColourId, secondary);
        panelContent.addAndMakeVisible(phraseLabel);
        for (auto* toggle : {&usePhrase, &repeat, &starredOnly})
        {
            setUiCaption(*toggle, toggle->getButtonText());
            setUiTitle(*toggle, toggle->getButtonText());
            panelContent.addAndMakeVisible(*toggle);
        }
        usePhrase.setEnabled(phrase.valid());
        usePhrase.setToggleState(phrase.valid(), juce::dontSendNotification);
        for (auto* button : {&previous, &play, &next, &stop, &rename, &star, &use, &remove})
        {
            styleButton(*button);
            setUiCaption(*button, button->getButtonText());
            setUiTitle(*button, button->getButtonText());
            panelContent.addAndMakeVisible(*button);
        }
        previous.onClick = [this] { step(-1); };
        next.onClick = [this] { step(1); };
        play.onClick = [this] { listen(); };
        stop.onClick = [this] { if (stopPreview) stopPreview(); setPreviewActive(false); setStatus({}); };
        rename.onClick = [this] { if (const auto* row = selected(); row && onRename) onRename(*row, name.getText().trim()); };
        use.onClick = [this] { if (const auto* row = selected(); row && onUse) onUse(*row, usePhrase.getToggleState() ? phrase : TimeRange{}); };
        remove.onClick = [this] { if (const auto* row = selected(); row && onRemove) onRemove(*row); };
        star.onClick = [this] { if (const auto* row = selected(); row && onStar) onStar(*row); };
        starredOnly.onClick = [this] { filterRows(selectedRow()); };
        name.onTextChange = [this] { updateActions(); };
        usePhrase.onClick = [this] { updateActions(); };
        layout = [this](juce::Rectangle<int> area) {
            auto headline = SettingsPanel::nextRow(area);
            trackLabel.setBounds(headline.removeFromLeft(headline.getWidth() / 2));
            phraseLabel.setBounds(headline);
            list.setBounds(area.removeFromTop(std::max(160, area.getHeight() - 5 * (SettingsPanel::rowHeight + SettingsPanel::padding))));
            area.removeFromTop(SettingsPanel::padding);
            auto options = SettingsPanel::nextRow(area);
            usePhrase.setBounds(options.removeFromLeft(245));
            repeat.setBounds(options.removeFromLeft(145));
            starredOnly.setBounds(options);
            setButtons(SettingsPanel::nextRow(area), {&previous, &play, &next, &stop});
            placeRow(area, nameLabel, name);
            setButtons(SettingsPanel::nextRow(area), {&rename, &star, &use, &remove});
        };
        setPreferredContentSize(690, 378, 340);
        setPreviewActive(false);
        updateActions();
    }

    ~TakeManagerView() override
    {
        list.setModel(nullptr);
        if (stopPreview) stopPreview();
    }

    void setTakes(std::vector<ManagedTake> takes, int preferred)
    {
        rows = std::move(takes);
        filterRows(preferred);
    }

    int selectedRow() const
    {
        const auto row = list.getSelectedRow();
        return juce::isPositiveAndBelow(row, visibleRows.size()) ? visibleRows[static_cast<size_t>(row)] : -1;
    }
    void auditionSelected() { listen(); }
    void setPreviewActive(bool active) { stop.setEnabled(active); }
    std::function<bool(ManagedTake, TimeRange, bool)> onPlay;
    std::function<void()> stopPreview;
    std::function<void(ManagedTake, juce::String)> onRename;
    std::function<void(ManagedTake, TimeRange)> onUse;
    std::function<void(ManagedTake)> onRemove, onStar;

    static juce::String title(const ManagedTake& row)
    {
        const auto lane = trf("Take {0}", {juce::String(row.lane)});
        return row.name.isEmpty() ? lane : lane + "  ·  " + row.name;
    }

private:
    void filterRows(int preferred)
    {
        visibleRows.clear();
        for (int row = 0; row < static_cast<int>(rows.size()); ++row)
            if (!starredOnly.getToggleState() || rows[static_cast<size_t>(row)].starred) visibleRows.push_back(row);
        list.updateContent();
        if (visibleRows.empty()) list.deselectAllRows();
        else
        {
            const auto match = std::lower_bound(visibleRows.begin(), visibleRows.end(), preferred);
            list.selectRow(match == visibleRows.end() ? getNumRows() - 1 : static_cast<int>(match - visibleRows.begin()));
        }
        selectedRowsChanged(list.getSelectedRow());
    }

    static juce::String format(TimeRange range)
    {
        return juce::String(range.start, 2) + "–" + juce::String(range.end, 2) + " s";
    }

    static void setButtons(juce::Rectangle<int> row, std::initializer_list<juce::TextButton*> buttons)
    {
        const auto width = (row.getWidth() - SettingsPanel::padding * (static_cast<int>(buttons.size()) - 1)) /
                           static_cast<int>(buttons.size());
        for (auto* button : buttons)
        {
            button->setBounds(row.removeFromLeft(width));
            row.removeFromLeft(SettingsPanel::padding);
        }
    }

    const ManagedTake* selected() const
    {
        const auto row = selectedRow();
        return row >= 0 ? &rows[static_cast<size_t>(row)] : nullptr;
    }

    bool overlapsPhrase(const ManagedTake& row) const
    {
        return !usePhrase.getToggleState() || std::min(phrase.end, row.range.end) > std::max(phrase.start, row.range.start);
    }

    void updateActions()
    {
        const auto* row = selected();
        previous.setEnabled(getNumRows() > 1);
        next.setEnabled(getNumRows() > 1);
        star.setEnabled(row && row->editable);
        const auto starAction = row && row->starred ? "Unstar take" : "Star take";
        setUiCaption(star, starAction);
        setUiTitle(star, starAction);
        play.setEnabled(row && overlapsPhrase(*row));
        use.setEnabled(row && row->editable && overlapsPhrase(*row));
        remove.setEnabled(row && row->removable);
        name.setEnabled(row && row->editable);
        rename.setEnabled(row && row->editable && name.getText().trim().isNotEmpty() && name.getText().trim() != row->name);
        phraseLabel.setText(usePhrase.getToggleState() ? format(phrase) : tr("Whole take"), juce::dontSendNotification);
    }

    void listen()
    {
        if (const auto* row = selected(); row && overlapsPhrase(*row) && onPlay)
            if (onPlay(*row, usePhrase.getToggleState() ? phrase : row->range, repeat.getToggleState())) setPreviewActive(true);
    }

    void step(int direction)
    {
        const auto count = getNumRows();
        if (count < 2) return;
        auto nextRow = std::max(0, list.getSelectedRow());
        for (int visited = 0; visited < count; ++visited)
        {
            nextRow = (nextRow + direction + count) % count;
            if (overlapsPhrase(rows[static_cast<size_t>(visibleRows[static_cast<size_t>(nextRow)])])) break;
        }
        list.selectRow(nextRow);
        listen();
    }

    int getNumRows() override { return static_cast<int>(visibleRows.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selectedRow) override
    {
        if (!juce::isPositiveAndBelow(row, getNumRows())) return;
        const auto& take = rows[static_cast<size_t>(visibleRows[static_cast<size_t>(row)])];
        g.fillAll(selectedRow ? interfaceColours.active : (row % 2 == 0 ? background : panel));
        auto bounds = juce::Rectangle<int>{0, 0, width, height}.reduced(SettingsPanel::padding, 0);
        auto timing = bounds.removeFromRight(135);
        g.setColour(secondary);
        g.drawText(format(take.range), timing, juce::Justification::centredRight);
        g.setColour(text);
        auto rating = bounds.removeFromLeft(20);
        if (take.starred)
        {
            g.setColour(accent);
            g.drawText(juce::String::charToString(0x2605), rating, juce::Justification::centredLeft);
        }
        g.setColour(text);
        g.drawFittedText(title(take), bounds, juce::Justification::centredLeft, 1);
    }

    void selectedRowsChanged(int) override
    {
        const auto* row = selected();
        name.setText(row ? row->name : juce::String{}, false);
        updateActions();
    }
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { listen(); }
    void returnKeyPressed(int) override { listen(); }

    TimeRange phrase;
    std::vector<ManagedTake> rows;
    std::vector<int> visibleRows;
    juce::ListBox list;
    juce::Label trackLabel, phraseLabel, nameLabel;
    juce::TextEditor name;
    juce::ToggleButton usePhrase{"Use the selected phrase"}, repeat{"Loop audition"}, starredOnly{"Starred only"};
    juce::TextButton previous{"Previous"}, play{"Audition"}, next{"Next"}, stop{"Stop audition"},
                     rename{"Rename"}, star{"Star take"}, use{"Use in comp"}, remove{"Delete take..."};
};
}
