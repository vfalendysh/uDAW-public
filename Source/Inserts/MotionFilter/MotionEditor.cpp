#include "MotionFilter.h"
#include "../../Shared/Ui/NoteIcon.h"

namespace studio
{
namespace
{
constexpr std::array<const char*, 3> groups {"Performance", "Clock", "Envelope"};
constexpr std::array<FactoryEffectPreset<10>, 10> factory {{
    {"Centre pass",      0, {  0,  65, .71f,  6,  8, 160, 120, 100, 0, 2}},
    {"Soft edge",        0, {-34,  55, .65f,  6,  8, 160, 120, 100, 0, 2}},
    {"Light frame",      0, { 42, -60, .80f,  6,  8, 160, 120, 100, 0, 2}},
    {"Drifting centre",  1, {  0,  65, .75f,  6,  8, 160, 110, 100, 1, 4}},
    {"Stepped light",    1, {-36,  28, 1.2f,  6,  8, 160, 130,  92, 1, 1}},
    {"Rolling bass cut", 1, { 34,  32, .95f,  6,  8, 160, 118,  90, 1, 2}},
    {"Pick and bloom",   2, {-60,  60, 1.4f, 12,  4, 215, 120, 100, 2, 2}},
    {"Transient shade",  2, {  0, -55, .76f,  9,  2,  85, 120,  88, 2, 2}},
    {"Keyed clearance",  2, {  0,  54, .71f, 12,  3, 155, 120, 100, 3, 2}},
    {"Keyed dusk",       2, {  0, -63, .85f,  9, 14, 320, 120, 100, 3, 2}},
}};

void drawSource(juce::Graphics& g, int choice)
{
    juce::Path symbol;
    switch (choice)
    {
        case MotionEngine::manual:
            g.drawEllipse(-8, -8, 16, 16, 1.6f);
            symbol.startNewSubPath(0, 0);
            symbol.lineTo(4, -5);
            g.fillEllipse(-1.6f, -1.6f, 3.2f, 3.2f);
            break;
        case MotionEngine::tempo:
            symbol.startNewSubPath(-8, 8);
            symbol.lineTo(-4, -9);
            symbol.lineTo(4, -9);
            symbol.lineTo(8, 8);
            symbol.closeSubPath();
            symbol.startNewSubPath(-1, 5);
            symbol.lineTo(8, -7);
            g.fillEllipse(3, -5, 4, 4);
            break;
        case MotionEngine::input:
            symbol.startNewSubPath(-10, 2);
            symbol.lineTo(-7, 2);
            symbol.lineTo(-4, -8);
            symbol.lineTo(0, 8);
            symbol.lineTo(4, -5);
            symbol.lineTo(7, 2);
            symbol.lineTo(10, 2);
            break;
        case MotionEngine::sidechain:
            g.drawEllipse(-10, -5, 10, 10, 1.6f);
            symbol.startNewSubPath(0, 0);
            symbol.lineTo(10, 0);
            symbol.lineTo(10, 4);
            symbol.startNewSubPath(6, 0);
            symbol.lineTo(6, 3);
            break;
    }
    g.strokePath(symbol, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawCycle(juce::Graphics& g, int choice)
{
    if (choice <= 2)
    {
        instrumentPanel::drawNoteIcon(g, 2 - choice);
        return;
    }
    if (choice == 3)
    {
        g.drawEllipse(-6.f, 4.f, 8.f, 5.5f, 1.6f);
        g.drawLine(2, 6, 2, -10, 1.6f);
        return;
    }
    g.drawEllipse(-6, -4, 12, 8, 1.8f);
    if (choice == 5)
        for (float x : {-9.f, 9.f}) g.drawLine(x, -6, x, 6, 1.6f);
}

void drawResponse(const PluginGraph::Plot& plot, MotionEngine::Response response, bool missingKey)
{
    using Plot = PluginGraph::Plot;
    auto& g = plot.graphics;
    const auto mint = reverbLab::mint, amber = reverbLab::amber;
    const auto area = plot.area.reduced(20, 0).withTrimmedTop(18).withTrimmedBottom(48);
    const auto xFor = [area](float hz) { return area.getX() + area.getWidth() * Plot::frequencyPosition(hz); };
    const auto yFor = [area](float db) {
        return area.getY() + (6.f - std::clamp(db, -42.f, 6.f)) * area.getHeight() / 48;
    };
    g.setFont(juce::FontOptions(12.f));
    for (int hz : {20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000})
    {
        const auto x = juce::roundToInt(xFor(static_cast<float>(hz)));
        g.setColour(mint.withAlpha(.14f));
        g.drawVerticalLine(x, area.getY(), area.getBottom());
        g.setColour(mint.withAlpha(.85f));
        g.drawText(hz < 1000 ? juce::String(hz) : juce::String(hz / 1000) + "k",
                   x - 20, juce::roundToInt(area.getBottom()) + 4, 40, 16, juce::Justification::centred);
    }
    for (int db : {0, -12, -24, -36})
    {
        const auto y = juce::roundToInt(yFor(static_cast<float>(db)));
        g.setColour(mint.withAlpha(.17f));
        g.drawHorizontalLine(y, area.getX(), area.getRight());
        g.setColour(mint);
        g.drawText(juce::String(db), juce::roundToInt(area.getX()) - 24, y - 8, 22, 16,
                   juce::Justification::centredRight);
    }
    juce::Path line;
    for (int i = 0; i <= 384; ++i)
    {
        const auto hz = Plot::frequency(i / 384.f);
        const auto y = yFor(juce::Decibels::gainToDecibels(response.magnitude(hz)));
        if (i == 0) line.startNewSubPath(xFor(hz), y);
        else line.lineTo(xFor(hz), y);
    }
    g.setColour(mint);
    g.strokePath(line, juce::PathStrokeType(2.f));
    line.lineTo(area.getRight(), area.getBottom());
    line.lineTo(area.getX(), area.getBottom());
    g.setGradientFill(juce::ColourGradient(mint.withAlpha(.29f), 0.f, area.getY(),
                                          mint.withAlpha(.025f), 0.f, area.getBottom(), false));
    g.fillPath(line);

    auto title = tr("Dry centre");
    if (response.mix > 0)
    {
        const auto x = xFor(response.cutoff);
        g.setColour(amber);
        g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom());
        g.fillEllipse(x - 4, yFor(juce::Decibels::gainToDecibels(response.magnitude(response.cutoff))) - 4, 8, 8);
        title = tr(response.sweep < 0 ? "Low pass" : "High pass") + "   " +
                juce::String(juce::roundToInt(response.cutoff)) + " Hz";
    }
    if (missingKey) title = tr("Choose a sidechain source on the insert.");
    g.setColour(amber);
    g.setFont(juce::FontOptions(13.f, juce::Font::bold));
    g.drawText(title, plot.area.toNearestInt().withHeight(18), juce::Justification::centred);
    auto strip = area.withY(plot.area.getBottom() - 20).withHeight(18);
    g.drawText(tr("Low pass"), strip.removeFromLeft(84), juce::Justification::centredLeft);
    g.drawText(tr("High pass"), strip.removeFromRight(84), juce::Justification::centredRight);
    const auto y = strip.getCentreY();
    const auto pointer = strip.getCentreX() + response.sweep * strip.getWidth() * .5f;
    g.setColour(mint.withAlpha(.28f));
    g.drawLine(strip.getX(), y, strip.getRight(), y, 2);
    g.setColour(mint);
    g.drawLine(strip.getCentreX(), y - 6, strip.getCentreX(), y + 6, 1.5f);
    g.setColour(amber);
    g.drawLine(strip.getCentreX(), y, pointer, y, 3);
    g.fillEllipse(pointer - 4, y - 4, 8, 8);
}
}

juce::AudioProcessorEditor* MotionFilter::createEditor()
{
    auto graph = std::make_unique<PluginGraph>("Filter response (dB)", [this](const auto& plot) {
        const auto preview = audition.displayValues();
        const EffectControlValues values {preview ? preview->data() : nullptr};
        const auto mode = values.get(source);
        const auto response = mode == MotionEngine::manual
            ? engine.manualResponse(values.get(sweep) * .01f, values.get(resonance), values.get(mix) * .01f)
            : engine.response();
        drawResponse(plot, response, mode == MotionEngine::sidechain && !engine.keyConnected());
        auto readout = source->choices[mode];
        if (mode == MotionEngine::tempo)
        {
            const auto division = values.get(cycle);
            readout += "   " + cycle->choices[division] + " " + tr(division <= 2 ? "beat" : "beats");
        }
        plot.graphics.setColour(reverbLab::mint);
        plot.graphics.drawText(readout, plot.area.toNearestInt().withHeight(18), juce::Justification::centredLeft);
    });
    graph->setGridVisible(false);
    auto* editor = new EffectEditor(*this, "Motion Filter", "Sweep left for low pass or right for high pass.",
                                    nullptr, {}, std::move(graph));
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen,
                                  EffectEditor::SelectorCaptions::visible, instrumentPanel::SpaceControls::groupGap, 5);
    editor->setChoiceIcon(*source, drawSource);
    editor->setChoiceIcon(*cycle, drawCycle);
    return addEffectPresets(editor, *this, "Motion Filter presets", factory, groups, audition);
}
}
