#include "DrumStepsView.h"

namespace studio
{
void DrumStepsView::Matrix::paint(juce::Graphics& g)
{
    auto cells = getLocalBounds().withTrimmedLeft(labelWidth);
    const auto heading = cells.removeFromTop(20);
    const int size = view.visibleSteps();
    const auto x = [&](int column) { return cells.getX() + column * cells.getWidth() / size; };
    g.setFont(11.0f);
    for (int i = 0; i < size; ++i)
    {
        g.setColour(i + view.first == view.position ? accent : secondary);
        g.drawText(juce::String(i + view.first + 1), x(i), 0, x(i+1)-x(i), heading.getHeight(), juce::Justification::centred);
    }
    const auto& steps = view.current;
    for (size_t laneIndex = 0; laneIndex < drumNotes.size(); ++laneIndex)
    {
        const auto y = cells.getY() + static_cast<int>(laneIndex) * SettingsPanel::rowHeight;
        const auto length = steps.lanes[laneIndex].count;
        g.setColour(laneIndex == view.row ? accent : text);
        g.drawFittedText(tr(drumNames[laneIndex]), 4, y, labelWidth - 42, SettingsPanel::rowHeight,
                         juce::Justification::centredLeft, 1);
        g.setColour(secondary);
        g.drawText(juce::String(length ? length : steps.columns), labelWidth - 38, y, 26,
                   SettingsPanel::rowHeight, juce::Justification::centredRight);
        for (int i = 0; i < size; ++i)
        {
            const auto at = view.first + i;
            const auto column = steps.columnAt(laneIndex, at);
            const auto& step = steps.rows[laneIndex][static_cast<size_t>(column)];
            const auto box = juce::Rectangle<int>(x(i), y, x(i+1)-x(i), SettingsPanel::rowHeight).reduced(1).toFloat();
            g.setColour(step.velocity > 0 ? interfaceColours.active.brighter(step.velocity * 0.004f)
                                           : panel.brighter(at % 4 == 0 ? 0.27f : 0.10f));
            g.fillRoundedRectangle(box, 3);
            if (step.velocity > 0 && step.chance < 100)
            {
                g.setColour(juce::Colour(0xffd6b775));
                g.fillRect(box.withY(box.getBottom() - 3).withHeight(2).withWidth(box.getWidth() * step.chance * 0.01f));
            }
            if (step.velocity > 0 && step.repeats > 1)
            {
                g.setColour(text);
                g.drawText(juce::String(step.repeats), box, juce::Justification::centred);
            }
            if (laneIndex == view.row && column == view.sourceColumn())
            {
                g.setColour(accent.withAlpha(at == view.position ? 1.0f : 0.4f));
                g.drawRoundedRectangle(box.reduced(0.5f), 3, 1.1f);
            }
        }
    }
}

void DrumStepsView::Matrix::mouseDown(const juce::MouseEvent& event)
{
    if (event.y < 20 || event.y >= getHeight() || event.x < 0 || event.x >= getWidth() || getWidth() <= labelWidth) return;
    const auto lane = static_cast<size_t>((event.y - 20) / SettingsPanel::rowHeight);
    if (lane >= drumNotes.size()) return;
    if (event.x < labelWidth) return view.select(lane, view.position, false);
    const auto index = ((event.x - labelWidth + 1) * view.visibleSteps() - 1) / (getWidth() - labelWidth);
    view.select(lane, view.first + index, !event.mods.isPopupMenu());
}

DrumStepsView::DrumStepsView(DrumSteps value)
    : SoundToolView("Drum step sequencer", "Click a hit to toggle it. Right-click to edit its lane and timing.",
                    TrackBadge::drums, "Steps"), current(std::move(value)), matrix(*this)
{
    using Grid = SettingsPanel;
    addRow(columnsLabel, columns, "Steps per pattern");
    configureSlider(columns, 1, DrumSteps::maximum, 1, current.columns);
    columns.setComponentID("pattern-steps");
    columns.onValueChange = [this] {
        current.columns = juce::roundToInt(columns.getValue());
        position = std::min(position, current.columns - 1);
        refreshPages();
    };
    Grid::styleChoice(pages, "Visible steps");
    setUiTitle(pages, "Visible steps");
    pages.setComponentID("step-page");
    panelContent.addAndMakeVisible(pages);
    pages.onChange = [this] { changePage(pages.getSelectedItemIndex()); };
    matrix.setComponentID("step-grid");
    panelContent.addAndMakeVisible(matrix);

    configureSlider(count, 0, DrumSteps::maximum, 1, 0);
    count.textFromValueFunction = [](double length) {
        return length == 0 ? tr("Auto") : juce::String(juce::roundToInt(length));
    };
    addRow(countLabel, count, "Lane steps");
    count.setComponentID("lane-steps");
    setUiTooltip(count, "Auto follows the pattern length. Shorter lanes repeat within the pattern.");
    count.onValueChange = [this] {
        current.lanes[row].count = juce::roundToInt(count.getValue());
        refresh();
    };
    configureSlider(phase, 0, DrumSteps::maximum - 1, 1, 0);
    addRow(phaseLabel, phase, "Lane offset (steps)");
    phase.setComponentID("lane-phase");
    phase.onValueChange = [this] {
        current.lanes[row].phase = juce::roundToInt(phase.getValue());
        refresh();
    };
    Grid::styleChoice(direction, "Lane direction");
    configureChoice(direction, std::array{"Forward", "Reverse", "Ping-pong"}, 0);
    addRow(directionLabel, direction, "Lane direction");
    direction.setComponentID("lane-direction");
    direction.onChange = [this] {
        if (direction.getSelectedId() < 1) return;
        current.lanes[row].direction = static_cast<DrumLane::Direction>(direction.getSelectedItemIndex());
        refresh();
    };

    constexpr std::array names {"Velocity", "Repeats", "Chance (%)", "Gate (%)", "Timing shift (%)"};
    constexpr std::array ids {"hit-velocity", "hit-repeats", "hit-chance", "hit-gate", "hit-shift"};
    configureSlider(values[0], 0, 127, 1, 0);
    configureSlider(values[1], 1, 4, 1, 1);
    configureSlider(values[2], 1, 100, 1, 100);
    configureSlider(values[3], 0, 100, 1, 0);
    values[3].textFromValueFunction = count.textFromValueFunction;
    configureSlider(values[4], -49, 49, 1, 0);
    setUiTooltip(values[3], "Gate sets the length of each repeat. Auto uses the original drum articulation.");
    setUiTooltip(values[4], "Move the hit and its repeats earlier or later by a percentage of one step.");
    for (size_t i = 0; i < values.size(); ++i)
    {
        addRow(labels[i], values[i], names[i]);
        values[i].setComponentID(ids[i]);
        values[i].onValueChange = [this] {
            const auto read = [&](size_t i) { return juce::roundToInt(values[i].getValue()); };
            active() = {read(0), read(1), read(2), read(3), read(4)};
            matrix.repaint();
        };
    }
    styleButton(preview);
    panelContent.addAndMakeVisible(preview);
    preview.onClick = [this] { if (audition) audition(patternFromSteps(current)); };
    done.setComponentID("step-apply");
    cancel.setComponentID("step-cancel");
    apply = [this] { return commit && commit(current); };
    constexpr int gridHeight = 20 + static_cast<int>(drumNotes.size()) * Grid::rowHeight;
    layout = [this](juce::Rectangle<int> area) {
        auto top = Grid::nextRow(area);
        preview.setBounds(top.removeFromRight(84));
        top.removeFromRight(Grid::padding);
        pages.setBounds(top.removeFromRight(120));
        columns.setBounds(Grid::fieldBounds(top.withTrimmedRight(Grid::padding), columnsLabel));
        matrix.setBounds(area.removeFromTop(gridHeight));
        area.removeFromTop(Grid::padding);
        placeRow(area, countLabel, count);
        placeRow(area, phaseLabel, phase);
        placeRow(area, directionLabel, direction);
        for (size_t i = 0; i < values.size(); ++i) placeRow(area, labels[i], values[i]);
    };
    refreshPages();
    constexpr int height = gridHeight + 9 * (Grid::rowHeight + Grid::padding);
    setPreferredContentSize(752, height, height);
}

void DrumStepsView::changePage(int index)
{
    if (index < 0 || index * pageLength >= current.columns) return;
    first = index * pageLength;
    position = std::clamp(position, first, first + visibleSteps() - 1);
    refresh();
}

void DrumStepsView::refreshPages()
{
    pages.clear(juce::dontSendNotification);
    for (int i = 0; i < current.columns; i += pageLength)
        pages.addItem(juce::String(i + 1) + " - " + juce::String(std::min(i + pageLength, current.columns)), i / pageLength + 1);
    pages.setSelectedItemIndex(position / pageLength, juce::dontSendNotification);
    pages.setEnabled(pages.getNumItems() > 1);
    changePage(position / pageLength);
}

void DrumStepsView::select(size_t lane, int column, bool toggle)
{
    row = lane;
    position = column;
    auto& step = active();
    if (toggle) step.velocity = step.velocity == 0 ? 94 : 0;
    if (toggle && step.velocity > 0 && hit) hit(drumNotes[row], step.velocity);
    refresh();
}

void DrumStepsView::refresh()
{
    const auto& lane = current.lanes[row];
    count.setValue(lane.count, juce::dontSendNotification);
    phase.setValue(lane.phase, juce::dontSendNotification);
    direction.setSelectedItemIndex(static_cast<int>(lane.direction), juce::dontSendNotification);
    const auto& step = active();
    const std::array fields {step.velocity, step.repeats, step.chance, step.gate, step.shift};
    for (size_t i = 0; i < values.size(); ++i) values[i].setValue(fields[i], juce::dontSendNotification);
    count.updateText();
    values[3].updateText();
    setStatus(tr(drumNames[row]) + " / " + tr("Step") + " " + juce::String(sourceColumn() + 1));
    matrix.repaint();
}
}
