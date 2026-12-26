#include "AtlasPanel.h"

namespace studio::atlas
{
namespace
{
using reverbLab::mint;
using reverbLab::amber;
constexpr int size = reverbLab::selectorSize, gap = SettingsPanel::padding;
constexpr std::array tabNames {"Oscillators", "Filters", "Modulation matrix", "Arpeggiator and echo"};

void waveIcon(juce::Graphics& g, int table)
{
    juce::Path trace;
    trace.startNewSubPath(-10.f, 0);
    for (int x = 1; x <= 40; ++x) trace.lineTo(x * .5f - 10, -8.f * wave(table, .5f, x / 40.f, 4));
    g.strokePath(trace, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved));
}

void filterIcon(juce::Graphics& g, int kind)
{
    juce::Path p;
    p.startNewSubPath(-9, kind == 0 ? -4.f : 7.f);
    p.lineTo(-3, -4);
    p.lineTo(0, -7);
    p.lineTo(3, -4);
    p.lineTo(9, kind == 2 ? -4.f : 7.f);
    g.strokePath(p, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved));
}

void routingIcon(juce::Graphics& g, int direction)
{
    if (direction == 3)
    {
        g.drawArrow({-9, 0, 9, 0}, 1.6f, 7, 5);
        return;
    }
    g.drawLine(-9, 0, -3, 0, 1.6f);
    if (direction != 1) g.drawArrow({-3, 0, 9, -7}, 1.6f, 6, 4);
    if (direction != 0) g.drawArrow({-3, 0, 9, 7}, 1.6f, 6, 4);
}

void matrixIcon(juce::Graphics& g, int choice)
{
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
        {
            const float x = col * 7.f - 9, y = row * 7.f - 9;
            if ((row + col + choice) % 3 == 0) g.fillEllipse(x, y, 4, 4);
            else g.drawEllipse(x, y, 4, 4, 1);
        }
}

void clockIcon(juce::Graphics& g, int choice)
{
    g.drawEllipse(-9, -9, 18, 18, 1.5f);
    g.drawLine(0, 0, 0, -6, 1.5f);
    const auto end = juce::Point<float>{}.getPointOnCircumference(5.f, 1.2f + choice * .9f);
    g.drawLine(0, 0, end.x, end.y, 1.6f);
}

void arpIcon(juce::Graphics& g, int choice)
{
    constexpr int heights[][4] {{0, 0, 0, 0}, {0, 1, 2, 3}, {3, 2, 1, 0}, {0, 2, 3, 1}};
    for (int i = 0; i < 4; ++i)
        g.fillRoundedRectangle(i * 5.f - 9.5f, 5.f - heights[choice][i] * 4.f, 4.f, 3.f, .75f);
}

instrumentPanel::IconPainter iconFor(size_t index)
{
    if (index < filters) return (index - oscillators) % 6 == bank ? waveIcon : routingIcon;
    if (index < matrix) return filterIcon;
    if (index < arpOrder) return (index - matrix) % 3 == source ? matrixIcon : routingIcon;
    return index == arpOrder ? arpIcon : clockIcon;
}
}

void Panel::drawFileIcon(juce::Graphics& g, int saving)
{
    if (saving)
    {
        g.drawRoundedRectangle(-8.f, -8.f, 16.f, 16.f, 1.f, 1.6f);
        g.drawRect(-4.f, -7.f, 8.f, 5.f, 1.4f);
        g.drawRect(-5.f, 2.f, 10.f, 6.f, 1.4f);
    }
    else
    {
        juce::Path folder;
        folder.startNewSubPath(-9, 6);
        folder.lineTo(-9, -7);
        folder.lineTo(-2, -7);
        folder.lineTo(1, -4);
        folder.lineTo(8, -4);
        folder.lineTo(8, -1);
        folder.lineTo(10, -1);
        folder.lineTo(7, 6);
        folder.closeSubPath();
        folder.startNewSubPath(-9, 6);
        folder.lineTo(-6, -1);
        folder.lineTo(8, -1);
        g.strokePath(folder, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved));
    }
}

Panel::Panel(WaveAtlas& owner, Draft& draft) : synth(owner)
{
    constexpr std::array<instrumentPanel::IconPainter, 4> icons {waveIcon, filterIcon, matrixIcon, arpIcon};
    for (int tab = 0; tab < 4; ++tab)
    {
        auto& button = tabs[tab];
        button.icon = icons[tab];
        button.choice = tab;
        button.setToggleable(true);
        button.setWantsKeyboardFocus(true);
        setUiTitle(button, tabNames[tab]);
        setUiTooltip(button, tabNames[tab]);
        button.setComponentID("atlas-tab-" + juce::String(tab));
        button.onClick = [this, tab] { select(tab); };
        addAndMakeVisible(button);
    }
    for (size_t i = oscillators; i < total; ++i)
    {
        auto& field = fields[i];
        auto& host = *static_cast<juce::RangedAudioParameter*>(synth.getParameters()[static_cast<int>(i)]);
        field.parameter = &draft.parameter(host);
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(&host))
        {
            field.menu = std::make_unique<instrumentPanel::IconChoiceMenu>(*choice, *field.parameter, iconFor(i));
            addChildComponent(*field.menu);
        }
        else
        {
            field.slider = std::make_unique<ValueHintSlider>();
            SettingsPanel::styleParameterSlider(*field.slider, look, host.getName(64));
            field.slider->setScrollWheelEnabled(false);
            field.slider->setComponentID(host.paramID);
            field.slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, SettingsPanel::rowHeight);
            field.link = std::make_unique<juce::SliderParameterAttachment>(*field.parameter, *field.slider, nullptr);
            addChildComponent(*field.slider);
        }
    }
    select(0);
    startTimerHz(20);
}

Panel::~Panel()
{
    for (auto& field : fields)
        if (field.slider) field.slider->setLookAndFeel(nullptr);
}

void Panel::select(int tab)
{
    selected = tab;
    for (int i = 0; i < 4; ++i) tabs[i].setToggleState(i == tab, juce::dontSendNotification);
    for (size_t i = oscillators; i < total; ++i)
    {
        const auto page = i < filters ? 0 : i < matrix ? 1 : i < arpOrder ? 2 : 3;
        auto& field = fields[i];
        if (field.slider) field.slider->setVisible(page == selected);
        if (field.menu) field.menu->setVisible(page == selected);
    }
    resized();
    repaint();
}

void Panel::place(size_t index, juce::Rectangle<int> area)
{
    auto& field = fields[index];
    if (field.slider) field.slider->setBounds(area.withSizeKeepingCentre(area.getWidth(), SettingsPanel::rowHeight));
    else
    {
        field.menu->setBounds(area.removeFromLeft(size).withSizeKeepingCentre(size, size));
        field.label = area.withTrimmedLeft(gap);
    }
}

void Panel::resized()
{
    if (getWidth() < 600 || getHeight() < 200) return;
    auto area = getLocalBounds().reduced(reverbLab::screenGlassInset + gap);
    auto row = area.removeFromTop(size);
    auto buttons = row.withSizeKeepingCentre(4 * size + 3 * gap, size);
    heading = row.withLeft(buttons.getRight() + gap);
    for (auto& tab : tabs)
    {
        tab.setBounds(buttons.removeFromLeft(size));
        buttons.removeFromLeft(gap);
    }
    area.removeFromTop(gap);
    body = area;
    const int columns = selected == 0 ? 7 : selected == 1 ? 6 : 4;
    const int rows = selected == 1 || selected == 3 ? 2 : 4;
    const int height = (area.getHeight() - 20) / rows;
    for (int col = 0; col < columns; ++col)
    {
        auto strip = SettingsPanel::nextColumn(area, columns - col);
        captions[col] = strip.removeFromTop(20);
        for (int line = 0; line < rows; ++line)
        {
            auto cell = strip.removeFromTop(height);
            if (selected == 3)
            {
                if (line == 0) place(arpOrder + col, cell);
                else if (col < 2) place(delayTime + col, cell.withTrimmedTop(20));
                continue;
            }
            if (col == 0) graphs[line] = cell.reduced(0, 6);
            else
            {
                const auto start = selected == 0 ? osc(line) : selected == 1 ? filter(line) : slot(line);
                place(start + col - 1, cell);
            }
        }
    }
}

float Panel::value(size_t i) const
{
    const auto& control = *fields[i].parameter;
    return control.convertFrom0to1(control.getValue());
}

void Panel::notify(const juce::String& text)
{
    message = text;
    messageTicks = 80;
    repaint();
}

void Panel::timerCallback()
{
    if (messageTicks > 0) --messageTicks;
    if (isShowing()) repaint();
}

void Panel::paint(juce::Graphics& g)
{
    reverbLab::screen(g, getLocalBounds().toFloat());
    if (body.isEmpty()) return;
    g.setFont(juce::FontOptions(15.f, juce::Font::bold));
    g.setColour(mint);
    g.drawFittedText(messageTicks ? message : tr(tabNames[selected]), heading, juce::Justification::centredRight, 1);
    const auto headers = [&](std::initializer_list<const char*> names) {
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        g.setColour(mint.withAlpha(.85f));
        size_t i = 0;
        for (const auto* name : names) g.drawFittedText(tr(name), captions[i++], juce::Justification::centredLeft, 1);
    };
    switch (selected)
    {
        case 0: headers({"Wave", "Table", "Position (%)", "Tune (st)", "Fine (ct)", "Level (%)", "Route"}); paintWaves(g); break;
        case 1: headers({"Path", "Filter", "Cutoff (Hz)", "Resonance (%)", "Pan (%)", "Level (%)"}); paintFilters(g); break;
        case 2: headers({"Slot", "Source", "Destination", "Amount (%)"}); paintMatrix(g); break;
        case 3: headers({"Order", "Step length", "Octaves", "Gate (%)"}); paintClock(g); break;
    }
    g.setColour(mint);
    g.setFont(juce::FontOptions(14.f, juce::Font::bold));
    for (const auto& field : fields)
        if (field.menu && field.menu->isVisible())
            g.drawFittedText(field.parameter->getText(field.parameter->getValue(), 80), field.label,
                             juce::Justification::centredLeft, 1);
}

void Panel::paintWaves(juce::Graphics& g) const
{
    for (int i = 0; i < 4; ++i)
    {
        auto row = graphs[i];
        g.setColour(amber);
        g.drawText(juce::String(i + 1), row.removeFromLeft(18), juce::Justification::centredLeft);
        const auto graph = row.toFloat();
        const auto id = osc(i);
        g.setColour(mint.withAlpha(.18f));
        g.drawHorizontalLine(row.getCentreY(), graph.getX(), graph.getRight());
        juce::Path trace;
        const int family = juce::roundToInt(value(id + bank));
        const float position = value(id + scan) * .01f;
        for (int j = 0; j <= 150; ++j)
        {
            const float phase = j / 150.f;
            const float x = graph.getX() + phase * graph.getWidth();
            const float y = graph.getCentreY() - .42f * graph.getHeight() * wave(family, position, phase, 5);
            if (j == 0) trace.startNewSubPath(x, y);
            else trace.lineTo(x, y);
        }
        g.setColour(mint.withAlpha(.3f + .007f * value(id + level)));
        g.strokePath(trace, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved));
    }
}

void Panel::paintFilters(juce::Graphics& g) const
{
    for (int i = 0; i < 2; ++i)
    {
        auto row = graphs[i];
        g.setColour(amber);
        g.drawText(i == 0 ? "A" : "B", row.removeFromLeft(18), juce::Justification::centredLeft);
        const PluginGraph::Plot plot {g, row.toFloat().reduced(0, 8)};
        const auto base = filter(i);
        const auto kind = juce::roundToInt(value(base + mode));
        const float damping = 1.8f - .015f * value(base + resonance);
        plot.drawGrid(mint.withAlpha(.14f));
        plot.curve([&](float x) {
            const float u = PluginGraph::Plot::frequency(x) / value(base + cutoff);
            const float magnitude = (kind == 0 ? 1.f : kind == 1 ? u * damping : u * u) /
                                    std::hypot(1 - u * u, u * damping);
            return (juce::Decibels::gainToDecibels(magnitude, -36.f) + 36.f) / 48.f;
        }, mint);
    }
}

void Panel::paintMatrix(juce::Graphics& g) const
{
    for (int i = 0; i < 4; ++i)
    {
        auto row = graphs[i];
        g.setColour(amber);
        g.drawText(juce::String(i + 1), row.removeFromLeft(24), juce::Justification::centredLeft);
        const float signedDepth = value(slot(i) + source) == 0 ? 0.f : value(slot(i) + depth) * .01f;
        const float x = static_cast<float>(row.getCentreX());
        const float y = static_cast<float>(row.getCentreY());
        g.setColour(mint.withAlpha(.2f));
        g.drawHorizontalLine(row.getCentreY(), static_cast<float>(row.getX()), static_cast<float>(row.getRight()));
        g.drawLine(x, y - 7, x, y + 7);
        const float end = x + .5f * row.getWidth() * signedDepth;
        g.setColour(signedDepth >= 0 ? mint : amber);
        g.drawLine(x, y, end, y, 3.f);
        g.fillEllipse(end - 3, y - 3, 6, 6);
    }
}

void Panel::paintClock(juce::Graphics& g) const
{
    constexpr std::array names {"Echo time", "Feedback (%)"};
    const auto y = body.getY() + 20 + (body.getHeight() - 20) / 2;
    for (int i = 0; i < 2; ++i)
        g.drawFittedText(tr(names[i]), captions[i].withY(y), juce::Justification::centredLeft, 1);
    auto status = body.withLeft(captions[2].getX()).withTop(y);
    g.drawFittedText(tr("Current step"), status.removeFromTop(20), juce::Justification::centredLeft, 1);
    const auto note = synth.currentStep();
    g.setColour(amber);
    g.setFont(juce::FontOptions(24.f, juce::Font::bold));
    g.drawText(note >= 0 ? juce::MidiMessage::getMidiNoteName(note, true, true, 4) : juce::String("--"),
               status, juce::Justification::centredLeft);
}
}
