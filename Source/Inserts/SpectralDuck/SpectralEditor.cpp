#include "SpectralDuck.h"

namespace studio
{
namespace
{
constexpr std::array<const char*, 3> groups {"Full range", "Low end", "Presence"};
constexpr std::array<FactoryEffectPreset<8>, 8> factory {{
    {"Open pocket",      0, {-30, 12, 12, 140,  30, 18000, 22, 100}},
    {"Gentle overlap",   0, {-36,  5, 32, 270,  40, 16000, 38,  76}},
    {"Deep imprint",     0, {-42, 24,  5, 195,  40, 20000, 18, 100}},
    {"Kick clearance",   1, {-34, 10,  2, 115,  25,   240, 55, 100}},
    {"Bass weave",       1, {-28,  7, 18, 220,  60,   540, 35,  90}},
    {"Voice in front",   2, {-40,  8, 10, 185, 220,  6600, 60,  93}},
    {"Bright transients",2, {-38,  6,  3,  75,2800, 14000, 28, 100}},
    {"Narrow cut",       2, {-32, 16,  8, 120, 600,  4800,  0, 100}},
}};

void drawSpectrum(const PluginGraph::Plot& plot, const SpectralEngine::Meter& meter,
                  float threshold, float low, float high)
{
    auto& g = plot.graphics;
    const auto mint = reverbLab::mint, amber = reverbLab::amber;
    const auto area = plot.area.reduced(36, 0).withTrimmedTop(10).withTrimmedBottom(22);
    const auto x = [area](float hz) {
        return area.getX() + area.getWidth() * std::clamp(PluginGraph::Plot::frequencyPosition(hz), 0.f, 1.f);
    };
    const auto keyY = [area](float db) {
        return area.getY() - std::clamp(db, -72.f, 0.f) * (area.getHeight() / 72);
    };
    g.setFont(juce::FontOptions(12.f));
    const auto left = x(std::min(low, high)), right = x(std::max(low, high));
    g.setColour(mint.withAlpha(.055f));
    g.fillRect(juce::Rectangle<float>(left, area.getY(), right - left, area.getHeight()));
    g.setColour(mint.withAlpha(.4f));
    for (auto edge : {left, right}) g.drawVerticalLine(juce::roundToInt(edge), area.getY(), area.getBottom());

    for (int hz : {20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000})
    {
        const auto centre = juce::roundToInt(x(static_cast<float>(hz)));
        g.setColour(mint.withAlpha(.14f));
        g.drawVerticalLine(centre, area.getY(), area.getBottom());
        g.setColour(mint.withAlpha(.82f));
        g.drawText(hz < 1000 ? juce::String(hz) : juce::String(hz / 1000) + "k",
                   centre - 20, juce::roundToInt(area.getBottom()) + 5, 40, 16, juce::Justification::centred);
    }
    for (int db = 0; db <= 72; db += 18)
    {
        const auto row = juce::roundToInt(keyY(static_cast<float>(-db)));
        g.setColour(mint.withAlpha(.14f));
        g.drawHorizontalLine(row, area.getX(), area.getRight());
        g.setColour(mint);
        g.drawText(juce::String(-db), juce::roundToInt(area.getX()) - 36, row - 8, 28, 16,
                   juce::Justification::centredRight);
        g.setColour(amber);
        g.drawText(juce::String(-db / 2), juce::roundToInt(area.getRight()) + 8, row - 8, 28, 16,
                   juce::Justification::centredLeft);
    }

    juce::Path key, cut;
    key.startNewSubPath(area.getX(), area.getBottom());
    cut.startNewSubPath(area.getX(), area.getY());
    const auto step = meter.binHz.load(std::memory_order_relaxed);
    float peak = 0;
    for (int i = 1; i < SpectralEngine::bins && i * step <= 20000.f; ++i)
    {
        const auto column = x(i * step);
        const auto reduction = meter.reductionDb[i].load(std::memory_order_relaxed);
        peak = std::max(peak, reduction);
        key.lineTo(column, keyY(meter.keyDb[i].load(std::memory_order_relaxed)));
        cut.lineTo(column, keyY(-2 * reduction));
    }
    key.lineTo(area.getRight(), area.getBottom());
    cut.lineTo(area.getRight(), area.getY());
    g.setGradientFill(juce::ColourGradient(mint.withAlpha(.45f), 0.f, area.getY(),
                                          mint.withAlpha(.05f), 0.f, area.getBottom(), false));
    g.fillPath(key);
    g.setColour(mint);
    g.strokePath(key, juce::PathStrokeType(1.5f));
    g.setColour(amber.withAlpha(.19f));
    g.fillPath(cut);
    g.setColour(amber);
    g.strokePath(cut, juce::PathStrokeType(2.f));

    g.setColour(mint.withAlpha(.62f));
    constexpr float dashes[] {4, 4};
    g.drawDashedLine({left, keyY(threshold), right, keyY(threshold)}, dashes, 2);
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    if (!meter.connected.load(std::memory_order_relaxed))
    {
        g.setColour(mint);
        g.drawFittedText(tr("Choose a sidechain source on the insert."), area.toNearestInt().translated(0, 14),
                         juce::Justification::centred, 1);
    }
    g.setColour(amber);
    g.drawText(tr("Reduction") + "   " + juce::String(peak, 1) + " dB",
               plot.area.toNearestInt().withHeight(18).translated(0, -20), juce::Justification::centredRight);
}
}

juce::AudioProcessorEditor* SpectralDuck::createEditor()
{
    auto graph = std::make_unique<PluginGraph>("Sidechain level (dB)", [this](const auto& plot) {
        const auto preview = audition.displayValues();
        const EffectControlValues values {preview ? preview->data() : nullptr};
        drawSpectrum(plot, engine.display(), values.get(threshold), values.get(low), values.get(high));
    });
    graph->setGridVisible(false);
    auto* editor = new EffectEditor(*this, "Spectral Duck", "Make space for the sidechain at matching frequencies.",
                                    nullptr, {}, std::move(graph));
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow,
                                  EffectEditor::SelectorCaptions::hidden, instrumentPanel::SpaceControls::groupGap, 5);
    return addEffectPresets(editor, *this, "Spectral Duck presets", factory, groups, audition);
}
}
