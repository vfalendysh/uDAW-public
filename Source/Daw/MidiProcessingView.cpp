#include "MidiProcessingView.h"
#include "MidiMelody.h"

namespace studio
{
MidiProcessingView::MidiProcessingView(MidiProcessorSettings& draft, ScaleLockMode& mode, bool pitchInstrument)
    : settings(draft), scaleLock(mode)
{
    setComponentID("midi-processing-page");
    addAndMakeVisible(page);
    page.addAndMakeVisible(chain);
    chain.addAndMakeVisible(scroll);
    scroll.setViewedComponent(&rows, false);
    scroll.setScrollBarsShown(true, false);
    SettingsPanel::styleLabel(tapLabel, "Record MIDI");
    SettingsPanel::styleChoice(tap, "Record MIDI");
    tap.setComponentID("midi-record-tap");
    tap.addItem(tr("Raw MIDI"), 1);
    tap.addItem(tr("Processed MIDI"), 2);
    tap.setSelectedId(settings.tap == MidiProcessorSettings::Tap::raw ? 1 : 2, juce::dontSendNotification);
    tap.onChange = [this] {
        settings.tap = tap.getSelectedId() == 2 ? MidiProcessorSettings::Tap::processed : MidiProcessorSettings::Tap::raw;
        if (changed) changed();
    };
    rows.addAndMakeVisible(tapLabel);
    rows.addAndMakeVisible(tap);
    if (pitchInstrument)
    {
        SettingsPanel::styleLabel(scaleLabel, "Scale Lock");
        SettingsPanel::styleChoice(scale, "Scale Lock");
        scale.setComponentID("midi-scale-lock");
        for (size_t i = 0; i < scaleLockNames.size(); ++i)
            scale.addItem(tr(scaleLockNames[i]), static_cast<int>(i) + 1);
        scale.setSelectedId(static_cast<int>(scaleLock) + 1, juce::dontSendNotification);
        setUiTooltip(scale, "Follow the key and scale in the current Override Track section.");
        scale.onChange = [this] {
            scaleLock = static_cast<ScaleLockMode>(scale.getSelectedId() - 1);
            if (changed) changed();
        };
        rows.addAndMakeVisible(scaleLabel);
        rows.addAndMakeVisible(scale);
    }
    SettingsPanel::styleLabel(processorLabel, "Selected processor");
    SettingsPanel::styleChoice(processor, "Selected processor");
    processor.setComponentID("midi-processor-type");
    processor.addItem(tr("Pass-through"), 1);
    int item = 2;
    for (const auto* division : MidiProcessorSlot::divisions)
        processor.addItem(tr("Live Quantize") + "  " + division, item++);
    for (int seed = 0; seed < melody::seedCount; ++seed)
        processor.addItem(tr("Seeded Melody") + "  " + juce::String(seed + 1), melody::firstChoice + seed);
    setUiTooltip(processor, "Live Quantize delays notes to the grid. T selects triplets. Seeded Melody plays four notes per trigger.");
    processor.onChange = [this] {
        const auto index = slots.getSelectedRow();
        const auto id = processor.getSelectedId();
        if (!juce::isPositiveAndBelow(index, getNumRows()) || id < 1) return;
        auto& slot = settings.slots[static_cast<size_t>(index)];
        if (id >= melody::firstChoice)
        {
            slot.type = melody::type;
            slot.state = juce::String(id - melody::firstChoice + 1);
        }
        else
        {
            slot.type = id == 1 ? MidiProcessorSlot::passthrough : MidiProcessorSlot::quantize;
            slot.state = id == 1 ? "" : MidiProcessorSlot::divisions[static_cast<size_t>(id - 2)];
        }
        updateRows(index);
    };
    rows.addAndMakeVisible(processorLabel);
    rows.addAndMakeVisible(processor);
    slots.setComponentID("midi-processor-list");
    slots.setTitle(tr("MIDI processors"));
    slots.setRowHeight(SettingsPanel::rowHeight);
    slots.setModel(this);
    slots.setColour(juce::ListBox::backgroundColourId, panel);
    slots.setColour(juce::ListBox::outlineColourId, grid);
    slots.setOutlineThickness(1);
    rows.addAndMakeVisible(slots);
    empty.setColour(juce::Label::textColourId, secondary);
    empty.setInterceptsMouseClicks(false, false);
    setUiCaption(empty, "No MIDI processors");
    rows.addAndMakeVisible(empty);
    const auto configure = [this](juce::TextButton& button, const char* id) {
        styleButton(button);
        setUiTitle(button, button.getButtonText());
        button.setComponentID(id);
        rows.addAndMakeVisible(button);
    };
    configure(add, "midi-processor-add");
    configure(up, "midi-processor-up");
    configure(down, "midi-processor-down");
    configure(remove, "midi-processor-remove");
    configure(bypass, "midi-processor-bypass");
    add.onClick = [this] {
        if (settings.slots.size() >= MidiProcessorSettings::maxSlots) return;
        settings.slots.emplace_back();
        updateRows(static_cast<int>(settings.slots.size()) - 1);
    };
    setUiTooltip(add, "Add a slot and choose its processor below the list.");
    up.onClick = [this] { move(-1); };
    down.onClick = [this] { move(1); };
    bypass.onClick = [this] {
        const auto index = slots.getSelectedRow();
        if (!juce::isPositiveAndBelow(index, getNumRows())) return;
        auto& slot = settings.slots[static_cast<size_t>(index)];
        slot.bypassed = !slot.bypassed;
        updateRows(index);
    };
    remove.onClick = [this] {
        const auto index = slots.getSelectedRow();
        if (!juce::isPositiveAndBelow(index, getNumRows())) return;
        settings.slots.erase(settings.slots.begin() + index);
        updateRows(std::min(index, getNumRows() - 1));
    };
    page.layout = [this, pitchInstrument](juce::Rectangle<int> area) {
        using Grid = SettingsPanel;
        chain.setBounds(area);
        const auto rowCount = pitchInstrument ? 6 : 5;
        layoutSettingsScroll(scroll, rows, chain.contentBounds(), rowCount * (Grid::rowHeight + Grid::padding));
        auto body = rows.getLocalBounds();
        if (pitchInstrument)
            scale.setBounds(Grid::fieldBounds(Grid::nextRow(body), scaleLabel));
        tap.setBounds(Grid::fieldBounds(Grid::nextRow(body), tapLabel));
        processor.setBounds(Grid::fieldBounds(body.removeFromBottom(Grid::rowHeight), processorLabel));
        body.removeFromBottom(Grid::padding);
        auto actions = body.removeFromBottom(Grid::rowHeight);
        body.removeFromBottom(Grid::padding);
        constexpr auto buttonWidth = 82;
        for (auto* button : {&add, &up, &down, &bypass, &remove})
        {
            button->setBounds(actions.removeFromLeft(buttonWidth));
            actions.removeFromLeft(Grid::padding);
        }
        slots.setBounds(body);
        empty.setBounds(body.reduced(Grid::padding, 0).removeFromTop(Grid::rowHeight));
    };
    selectedRowsChanged(-1);
}

MidiProcessingView::~MidiProcessingView() { slots.setModel(nullptr); }

void MidiProcessingView::resized() { page.setBounds(getLocalBounds()); }

int MidiProcessingView::getNumRows() { return static_cast<int>(settings.slots.size()); }

juce::String MidiProcessingView::getNameForRow(int row)
{
    if (!juce::isPositiveAndBelow(row, getNumRows())) return {};
    const auto& slot = settings.slots[static_cast<size_t>(row)];
    if (!MidiProcessorSlot::known(slot.type)) return tr("Unavailable MIDI processor") + " (" + slot.type + ")";
   #if defined(UDAW_ENABLE_TESTS)
    if (slot.type == MidiProcessorSlot::testTransform) return tr("Test MIDI transform");
   #endif
    if (slot.type == melody::type) return tr("Seeded Melody") + "  " + slot.state;
    if (slot.type == MidiProcessorSlot::quantize) return tr("Live Quantize") + "  " + slot.state;
    return tr("Pass-through");
}

void MidiProcessingView::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, getNumRows())) return;
    if (selected) g.fillAll(interfaceColours.active);
    const auto& slot = settings.slots[static_cast<size_t>(row)];
    const auto name = getNameForRow(row) + (slot.bypassed ? " (" + tr("Bypassed") + ")" : juce::String{});
    g.setColour(selected || !slot.bypassed ? text : secondary);
    g.drawFittedText(name, juce::Rectangle<int>{width, height}.reduced(SettingsPanel::padding, 0),
                     juce::Justification::centredLeft, 1);
}

void MidiProcessingView::selectedRowsChanged(int index)
{
    add.setEnabled(settings.slots.size() < MidiProcessorSettings::maxSlots);
    empty.setVisible(settings.slots.empty());
    const auto valid = juce::isPositiveAndBelow(index, getNumRows());
    int item = 0;
    if (valid)
    {
        const auto& slot = settings.slots[static_cast<size_t>(index)];
        if (slot.type == MidiProcessorSlot::passthrough) item = 1;
        if (slot.type == melody::type && slot.state.getIntValue() >= 1 && slot.state.getIntValue() <= melody::seedCount)
            item = melody::firstChoice + slot.state.getIntValue() - 1;
        const auto otherMelody = std::any_of(settings.slots.begin(), settings.slots.end(), [&](const auto& other) {
            return other.id != slot.id && other.type == melody::type;
        });
        for (int seed = 0; seed < melody::seedCount; ++seed)
            processor.setItemEnabled(melody::firstChoice + seed, !otherMelody);
        if (slot.type == MidiProcessorSlot::quantize)
            for (size_t i = 0; i < MidiProcessorSlot::divisions.size(); ++i)
                if (slot.state == MidiProcessorSlot::divisions[i]) item = static_cast<int>(i) + 2;
    }
    processor.setSelectedId(item, juce::dontSendNotification);
    processor.setEnabled(item != 0);
    processor.setTextWhenNothingSelected(valid ? getNameForRow(index) : tr("Select a slot"));
    up.setEnabled(valid && index > 0);
    down.setEnabled(valid && index + 1 < getNumRows());
    remove.setEnabled(valid);
    bypass.setEnabled(valid);
    const auto disabled = valid && settings.slots[static_cast<size_t>(index)].bypassed;
    setUiCaption(bypass, disabled ? "Enable" : "Bypass");
    setUiTitle(bypass, disabled ? "Enable" : "Bypass");
}

void MidiProcessingView::updateRows(int selection)
{
    slots.updateContent();
    slots.selectRow(selection);
    slots.repaint();
    selectedRowsChanged(selection);
    if (changed) changed();
}

void MidiProcessingView::move(int step)
{
    const auto index = slots.getSelectedRow();
    const auto destination = index + step;
    if (!juce::isPositiveAndBelow(index, getNumRows()) || !juce::isPositiveAndBelow(destination, getNumRows())) return;
    std::swap(settings.slots[static_cast<size_t>(index)], settings.slots[static_cast<size_t>(destination)]);
    updateRows(destination);
}
}
