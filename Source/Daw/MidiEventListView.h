#pragma once

#include "SoundToolViews.h"
#include <charconv>

namespace studio
{
class MidiEventListView final : public SoundToolView, private juce::ListBoxModel
{
    enum Kind { note = 1, controller, sustain, bend, program };
    struct Item { bool note; size_t index; double beat; };
public:
    explicit MidiEventListView(const MidiPattern& original, double at)
        : SoundToolView("MIDI event list", "Edit notes, controllers, sustain, pitch bend and program changes in this pattern.",
                        TrackBadge::piano, "Pattern events"), pattern(original)
    {
        fields = {&beat, &channel, &first, &second, &length};
        for (size_t i = 0; i < fields.size(); ++i)
        {
            fields[i]->setInputRestrictions(18, "-0123456789.");
            fields[i]->setSelectAllWhenFocused(true);
            addRow(labels[i], *fields[i], "");
        }
        SettingsPanel::styleChoice(kind, "Event type");
        configureChoice(kind, std::array{"Note", "Control change", "Sustain pedal", "Pitch bend", "Program change"}, 0);
        addRow(kindLabel, kind, "Event type");
        kind.onChange = [this] { updateLabels(); };
        setText(beat, std::clamp(at, 0.0, std::max(0.0, original.beats - MidiPattern::minimumLength)));
        setText(channel, 1);
        setText(first, 60);
        setText(second, 100);
        setText(length, std::min(0.25, original.beats));
        constexpr std::array headings {"Beat", "Channel", "Event"};
        for (size_t i = 0; i < columns.size(); ++i)
        {
            SettingsPanel::styleLabel(columns[i], headings[i]);
            panelContent.addAndMakeVisible(columns[i]);
        }
        panelContent.addAndMakeVisible(list);
        list.setModel(this);
        list.setColour(juce::ListBox::backgroundColourId, background);
        list.setRowHeight(SettingsPanel::rowHeight);
        for (auto* button : {&add, &replace, &remove})
        {
            setUiTitle(*button, button->getButtonText());
            styleButton(*button);
            button->setWantsKeyboardFocus(true);
            panelContent.addAndMakeVisible(*button);
        }
        add.onClick = [this] { store(false); };
        replace.onClick = [this] { store(true); };
        remove.onClick = [this] {
            if (auto item = selected())
            {
                erase(pattern, *item);
                rebuild();
            }
        };
        apply = [this] { return !submit || submit(pattern); };
        layout = [this](juce::Rectangle<int> area) {
            const auto header = columnBounds(SettingsPanel::nextRow(area));
            for (size_t i = 0; i < columns.size(); ++i) columns[i].setBounds(header[i]);
            list.setBounds(area.removeFromTop(area.getHeight() - editControlsHeight - SettingsPanel::padding));
            area.removeFromTop(SettingsPanel::padding);
            placeRow(area, kindLabel, kind);
            for (size_t i = 0; i < fields.size(); ++i) placeRow(area, labels[i], *fields[i]);
            auto actions = SettingsPanel::nextRow(area);
            for (auto* button : {&add, &replace, &remove})
            {
                button->setBounds(actions.removeFromLeft(120));
                actions.removeFromLeft(SettingsPanel::padding);
            }
        };
        updateLabels();
        rebuild();
        constexpr auto fixedHeight = editControlsHeight + SettingsPanel::rowHeight + 2 * SettingsPanel::padding;
        setPreferredContentSize(620, fixedHeight + 6 * SettingsPanel::rowHeight, fixedHeight + SettingsPanel::rowHeight);
    }

    ~MidiEventListView() override { list.setModel(nullptr); }
    std::function<bool(const MidiPattern&)> submit;
    std::function<int(int, double)> constrainPitch;

private:
    static constexpr int editControlsHeight = 7 * SettingsPanel::rowHeight + 6 * SettingsPanel::padding;

    static std::array<juce::Rectangle<int>, 3> columnBounds(juce::Rectangle<int> row)
    {
        const auto beatColumn = row.removeFromLeft(90);
        const auto channelColumn = row.removeFromLeft(80);
        return {beatColumn, channelColumn, row};
    }

    static void setText(juce::TextEditor& field, double value) { field.setText(juce::String(value, 15).trimCharactersAtEnd("0").trimCharactersAtEnd("."), false); }

    template<class Number>
    static bool read(const juce::TextEditor& field, Number& value)
    {
        const auto input = field.getText().trim();
        const auto* start = input.toRawUTF8();
        const auto* end = start + input.getNumBytesAsUTF8();
        const auto result = std::from_chars(start, end, value);
        return result.ec == std::errc{} && result.ptr == end;
    }

    void updateLabels()
    {
        const auto mode = kind.getSelectedId();
        const std::array captions {"Beat in pattern", "MIDI channel", mode == note ? "Note number" : mode == controller ? "Controller number" :
                                   mode == sustain ? "Pedal value" : mode == program ? "Program number (0-127)" : "Pitch bend value",
                                   mode == note ? "Velocity" : "Controller value", "Note length (beats)"};
        for (size_t i = 0; i < fields.size(); ++i)
        {
            SettingsPanel::styleLabel(labels[i], captions[i]);
            setUiTitle(*fields[i], captions[i]);
        }
        second.setEnabled(mode == note || mode == controller);
        length.setEnabled(mode == note);
    }

    int getNumRows() override { return static_cast<int>(items.size()); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool active) override
    {
        if (!juce::isPositiveAndBelow(row, static_cast<int>(items.size()))) return;
        g.fillAll(active ? interfaceColours.active : row % 2 == 0 ? background : panel);
        g.setColour(text);
        const auto item = items[static_cast<size_t>(row)];
        const auto label = [&] {
            if (item.note)
            {
                const auto& event = pattern.notes[item.index];
                return tr("Note") + " " + juce::MidiMessage::getMidiNoteName(event.key, true, true, 4) + "  /  " +
                       tr("Velocity") + " " + juce::String(event.velocity) + "  /  " + juce::String(event.length, 3);
            }
            const auto& event = pattern.controls[item.index];
            if (event.isProgramChange()) return tr("Program change") + "  /  " + juce::String(event.first);
            if ((event.status & 0xf0) == 0xe0) return tr("Pitch bend") + "  /  " + juce::String((event.first | (event.second << 7)) - 8192);
            return (event.first == 64 ? tr("Sustain pedal") : tr("Control change") + " " + juce::String(event.first)) +
                   "  /  " + juce::String(event.second);
        }();
        const auto midiChannel = item.note ? pattern.notes[item.index].channel : (pattern.controls[item.index].status & 0xf) + 1;
        const auto cells = columnBounds(juce::Rectangle<int>{width, height});
        const auto inset = SettingsPanel::checkboxInset;
        g.drawText(juce::String(item.beat, 3), cells[0].withTrimmedLeft(inset), juce::Justification::centredLeft);
        g.drawText(juce::String(midiChannel), cells[1].withTrimmedLeft(inset), juce::Justification::centredLeft);
        g.drawFittedText(label, cells[2].reduced(inset, 0), juce::Justification::centredLeft, 1);
    }

    std::optional<Item> selected() const
    {
        const auto index = list.getSelectedRow();
        return juce::isPositiveAndBelow(index, static_cast<int>(items.size())) ? std::optional{items[static_cast<size_t>(index)]} : std::nullopt;
    }

    void selectedRowsChanged(int) override
    {
        const auto item = selected();
        replace.setEnabled(item.has_value());
        remove.setEnabled(item.has_value());
        if (!item) return;
        setText(beat, item->beat);
        if (item->note)
        {
            const auto& event = pattern.notes[item->index];
            kind.setSelectedId(note, juce::dontSendNotification);
            setText(channel, event.channel);
            setText(first, event.key);
            setText(second, event.velocity);
            setText(length, event.length);
        }
        else
        {
            const auto& event = pattern.controls[item->index];
            const auto mode = event.isProgramChange() ? program : (event.status & 0xf0) == 0xe0 ? bend :
                              event.first == 64 ? sustain : controller;
            kind.setSelectedId(mode, juce::dontSendNotification);
            setText(channel, (event.status & 0xf) + 1);
            setText(first, mode == bend ? (event.first | (event.second << 7)) - 8192 : mode == sustain ? event.second : event.first);
            setText(second, event.second);
        }
        updateLabels();
    }

    static void erase(MidiPattern& target, Item item)
    {
        if (item.note) target.notes.erase(target.notes.begin() + static_cast<std::ptrdiff_t>(item.index));
        else target.controls.erase(target.controls.begin() + static_cast<std::ptrdiff_t>(item.index));
    }

    void store(bool replacing)
    {
        constexpr auto invalid = "Choose valid event values within the pattern.";
        int ch = 0, a = 0, b = 0;
        double at = 0, span = 0;
        const auto mode = kind.getSelectedId();
        if (!read(beat, at) || !read(channel, ch) || !read(first, a) || ch < 1 || ch > 16 ||
            ((mode == note || mode == controller) && !read(second, b))) { setStatus(invalid); return; }
        auto changed = pattern;
        const auto old = replacing ? selected() : std::nullopt;
        const auto editingNote = old && old->note && mode == note;
        const auto editingControl = old && !old->note && mode != note;
        if (old && !editingNote && !editingControl) erase(changed, *old);
        if (mode == note)
        {
            if (!read(length, span) || !juce::isPositiveAndBelow(a, 128)) { setStatus(invalid); return; }
            auto event = editingNote ? pattern.notes[old->index] : MidiNote{};
            if (constrainPitch && (!editingNote || a != event.key || at != event.beat)) a = constrainPitch(a, at);
            event.beat = at;
            event.length = span;
            event.channel = ch;
            event.key = a;
            event.velocity = b;
            if (editingNote) changed.notes[old->index] = event;
            else changed.notes.push_back(event);
        }
        else
        {
            if (mode == bend && (a < -8192 || a > 8191)) { setStatus(invalid); return; }
            if (mode == bend) { b = (a + 8192) >> 7; a = (a + 8192) & 127; }
            if (mode == sustain) { b = a; a = 64; }
            const MidiControl event {at, (mode == bend ? 0xe0 : mode == program ? 0xc0 : 0xb0) + ch - 1, a, b};
            if (editingControl) changed.controls[old->index] = event;
            else changed.controls.push_back(event);
        }
        if (!changed.valid()) { setStatus(invalid); return; }
        std::stable_sort(changed.controls.begin(), changed.controls.end(), [](const auto& left, const auto& right) { return left.beat < right.beat; });
        pattern = std::move(changed);
        rebuild();
        setStatus({});
    }

    void rebuild()
    {
        list.deselectAllRows();
        items.clear();
        for (size_t i = 0; i < pattern.notes.size(); ++i) items.push_back({true, i, pattern.notes[i].beat});
        for (size_t i = 0; i < pattern.controls.size(); ++i) items.push_back({false, i, pattern.controls[i].beat});
        std::stable_sort(items.begin(), items.end(), [](Item a, Item b) { return a.beat < b.beat; });
        list.updateContent();
        selectedRowsChanged(-1);
    }

    MidiPattern pattern;
    std::vector<Item> items;
    juce::Label kindLabel;
    std::array<juce::Label, 5> labels;
    std::array<juce::Label, 3> columns;
    std::array<SettingsTextEditor*, 5> fields;
    SettingsTextEditor beat, channel, first, second, length;
    juce::ComboBox kind;
    juce::ListBox list {"Pattern events"};
    juce::TextButton add {"Add"}, replace {"Update"}, remove {"Remove"};
};
}
