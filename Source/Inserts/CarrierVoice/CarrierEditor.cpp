#include "CarrierVoice.h"

namespace studio
{
namespace
{
constexpr std::array<const char*, 4> groups {"Self", "Synth", "Noise", "External"};
constexpr std::array<FactoryEffectPreset<9>, 12> factory {{
    {"Vowel mirror",   0, {110,  4,  5,  52,  0,     2, 100, -3, 0}},
    {"Lifted speech",  0, {110,  8,  3,  74,  1.5f,  5,  86, -3, 0}},
    {"Low reflection", 0, {110,  5, 12, 128, -2,    -2,  90, -4, 0}},
    {"Copper throat",  1, {110,  3,  4,  55,  0,     3, 100, -3, 1}},
    {"High filament",  1, {247,  5,  2,  42,  1,     6, 100, -4, 1}},
    {"Deep current",   1, { 73,  6, 14, 174, -1.5f, -2,  85, -3, 1}},
    {"Paper whisper",  2, {110,  7,  3,  66,  0,     2, 100, -4, 2}},
    {"Breath marks",   2, {110, 10,  1,  25,  1,     5,  72, -5, 2}},
    {"Silver haze",    2, {110,  7, 19, 212, -1,    -1,  95, -4, 2}},
    {"Singing keys",   3, {110,  9,  4,  60,  0,     2, 100, -3, 3}},
    {"Glass mouth",    3, {110, 12,  2,  46,  2,     4, 100, -4, 3}},
    {"Warm imprint",   3, {110,  6, 15, 144, -1,    -3,  88, -3, 3}},
}};

void drawCarrier(juce::Graphics& g, int choice)
{
    juce::Path symbol;
    switch (choice)
    {
        case CarrierEngine::self:
            g.drawRoundedRectangle(-3.5f, -10, 7, 12, 3.5f, 1.6f);
            symbol.startNewSubPath(-7, -3);
            symbol.cubicTo(-7, 8, 7, 8, 7, -3);
            symbol.startNewSubPath(0, 5);
            symbol.lineTo(0, 9);
            symbol.startNewSubPath(-4, 9);
            symbol.lineTo(4, 9);
            break;
        case CarrierEngine::synth:
            symbol.startNewSubPath(-10, 7);
            symbol.lineTo(-1, -7);
            symbol.lineTo(-1, 7);
            symbol.lineTo(9, -7);
            symbol.lineTo(9, 7);
            break;
        case CarrierEngine::noise:
        {
            constexpr std::array<float, 11> values {0, 5, -8, 2, -4, 9, -2, 4, -7, 5, 0};
            symbol.startNewSubPath(-10, values.front());
            for (size_t i = 1; i < values.size(); ++i)
                symbol.lineTo(-10.f + 2.f * i, values[i]);
            break;
        }
        case CarrierEngine::external:
            symbol.startNewSubPath(-6, -4);
            symbol.lineTo(6, -4);
            symbol.lineTo(6, 0);
            symbol.quadraticTo(6, 5, 0, 5);
            symbol.quadraticTo(-6, 5, -6, 0);
            symbol.closeSubPath();
            for (float x : {-3.f, 3.f})
            {
                symbol.startNewSubPath(x, -9);
                symbol.lineTo(x, -4);
            }
            symbol.startNewSubPath(0, 5);
            symbol.lineTo(0, 10);
            break;
    }
    g.strokePath(symbol, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawBands(const PluginGraph::Plot& plot, const CarrierEngine::Display& meter, bool missing)
{
    auto& g = plot.graphics;
    const auto mint = reverbLab::mint, amber = reverbLab::amber;
    auto area = plot.area;
    const auto legend = area.removeFromTop(26.f);
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    if (missing)
    {
        g.setColour(amber);
        g.drawFittedText(tr("Choose a carrier track as the sidechain."), legend.toNearestInt(),
                         juce::Justification::centred, 1);
    }
    else
    {
        g.setColour(mint);
        g.drawText(tr("Voice envelope"), legend.withTrimmedRight(legend.getWidth() * .5f + 12),
                   juce::Justification::centredRight);
        g.setColour(amber);
        g.drawText(tr("Carrier response"), legend.withTrimmedLeft(legend.getWidth() * .5f + 12),
                   juce::Justification::centredLeft);
    }
    auto labels = area.removeFromBottom(20);
    g.setFont(juce::FontOptions(12.f));
    for (int row = 0; row < 5; ++row)
    {
        g.setColour(mint.withAlpha(.13f));
        const auto y = area.getY() + row * area.getHeight() * .25f;
        g.drawHorizontalLine(juce::roundToInt(y), area.getX(), area.getRight());
    }
    const auto pitch = area.getWidth() / CarrierEngine::count;
    for (int i = 0; i < CarrierEngine::count; ++i)
    {
        const auto centre = area.getX() + pitch * (i + .5f);
        const auto bar = [&](float x, float level, juce::Colour colour) {
            const auto db = juce::Decibels::gainToDecibels(level, -60.f);
            const auto height = std::max(2.f, area.getHeight() * std::clamp(1.f + db / 60.f, 0.f, 1.f));
            const auto y = area.getBottom() - height;
            g.setGradientFill(juce::ColourGradient(colour, 0.f, y, colour.withAlpha(.45f), 0.f, area.getBottom(), false));
            g.fillRoundedRectangle(x, y, pitch * .30f, height, 2);
        };
        bar(centre - pitch * .33f, meter.analysis[i].load(std::memory_order_relaxed), mint);
        bar(centre + pitch * .03f, 6 * meter.synthesis[i].load(std::memory_order_relaxed), amber);
        const auto hz = 110.f * std::pow(75.f, i / static_cast<float>(CarrierEngine::count - 1));
        const auto label = hz < 1000 ? juce::String(juce::roundToInt(hz)) : juce::String(hz * .001f, 1) + "k";
        g.setColour(mint.withAlpha(.85f));
        g.drawText(label, labels.withX(centre - pitch * .5f).withWidth(pitch), juce::Justification::centred);
    }
}
}

juce::AudioProcessorEditor* CarrierVoice::createEditor()
{
    auto graph = std::make_unique<PluginGraph>("Band frequency (Hz)", [this](const auto& plot) {
        const auto preview = audition.displayValues();
        const EffectControlValues values {preview ? preview->data() : nullptr};
        const auto& meter = engine.display();
        const auto mode = values.get(source);
        drawBands(plot, meter, mode == CarrierEngine::external && !meter.connected.load(std::memory_order_relaxed));
        plot.graphics.setFont(juce::FontOptions(12.f, juce::Font::bold));
        plot.graphics.setColour(reverbLab::mint);
        plot.graphics.drawText(source->choices[mode], plot.area.toNearestInt().withHeight(26),
                               juce::Justification::centredLeft);
    });
    graph->setGridVisible(false);
    auto* editor = new EffectEditor(*this, "Carrier Voice", "Shape a carrier with the voice on the main input.",
                                    nullptr, {}, std::move(graph));
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen,
                                  EffectEditor::SelectorCaptions::visible, instrumentPanel::SpaceControls::groupGap, 5);
    editor->setChoiceIcon(*source, drawCarrier);
    return addEffectPresets(editor, *this, "Carrier Voice presets", factory, groups, audition);
}
}
