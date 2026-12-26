#include "PhaseAlign.h"

namespace studio
{
namespace
{
constexpr std::array groups {"Measurement", "Polarity", "Timing"};
constexpr std::array factory {
    FactoryEffectPreset<5>{"Measure Only", 0, {0, 0, 0, 256, 5}},
    FactoryEffectPreset<5>{"Near Centre", 0, {0, 0, 0, 32, 5}},
    FactoryEffectPreset<5>{"Fine Search", 0, {0, 0, 0, 8, 5}},
    FactoryEffectPreset<5>{"Invert Left", 1, {1, 1, 0, 256, 5}},
    FactoryEffectPreset<5>{"Invert Right", 1, {1, 2, 0, 256, 5}},
    FactoryEffectPreset<5>{"Invert Both", 1, {1, 3, 0, 256, 5}},
    FactoryEffectPreset<5>{"Left One Sample Later", 2, {1, 0, 1, 32, 5}},
    FactoryEffectPreset<5>{"Left One Sample Earlier", 2, {1, 0, -1, 32, 5}}
};

void drawMode(juce::Graphics& g, int mode)
{
    if (mode == 0)
    {
        juce::Path meter;
        const auto halfPi = juce::MathConstants<float>::halfPi;
        meter.addCentredArc(0.f, 4.f, 10.f, 10.f, 0.f, -halfPi, halfPi, true);
        meter.startNewSubPath(0.f, 4.f);
        meter.lineTo(4.f, -2.f);
        g.strokePath(meter, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.fillEllipse(-2.f, 2.f, 4.f, 4.f);
        return;
    }
    g.drawLine(0.f, -10.f, 0.f, 10.f, 1.6f);
    g.drawArrow({-11.f, 0.f, -2.f, 0.f}, 1.6f, 7.f, 4.f);
    g.drawArrow({11.f, 0.f, 2.f, 0.f}, 1.6f, 7.f, 4.f);
}

void drawPolarity(juce::Graphics& g, int polarity)
{
    // Top trace is the left channel. The lower trace is the right.
    juce::Path waves;
    for (int channel = 0; channel < 2; ++channel)
    {
        const auto y = channel == 0 ? -5.f : 5.f;
        const auto height = (polarity & (1 << channel)) ? 5.f : -5.f;
        waves.startNewSubPath(-10.f, y);
        waves.cubicTo(-7.f, y + height, -3.f, y + height, 0.f, y);
        waves.cubicTo(3.f, y - height, 7.f, y - height, 10.f, y);
    }
    g.strokePath(waves, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::String signedValue(int value)
{
    return (value > 0 ? "+" : "") + juce::String(value);
}

juce::String status(const AlignmentMeter::Result& result)
{
    if (!result.signal) return tr("Play a stereo signal to measure the input.");
    if (std::abs(result.peak) < .35f) return tr("No clear match between the input channels.");
    if (result.ambiguous) return tr("Multiple matches. Narrow the search range.");
    return trf("Left offset {0} samples", {signedValue(result.delay)}) + "     " +
           tr(result.peak < 0 ? "Opposite polarity" : "Same polarity") + "     r " + juce::String(result.peak, 3);
}

void drawMeasurement(const PluginGraph::Plot& plot, int range, const AlignmentMeter::Result& result)
{
    auto& g = plot.graphics;
    auto area = plot.area;
    g.setFont(juce::FontOptions(13.f, juce::Font::bold));
    g.setColour(reverbLab::amber);
    g.drawFittedText(status(result), area.removeFromTop(22.f).toNearestInt(), juce::Justification::centredLeft, 1);
    g.setColour(reverbLab::mint);
    const auto scale = area.removeFromBottom(18.f);
    g.drawText(signedValue(-range), scale, juce::Justification::centredLeft);
    g.drawText(tr("0 samples"), scale, juce::Justification::centred);
    g.drawText(signedValue(range), scale, juce::Justification::centredRight);

    const PluginGraph::Plot graph {g, area.reduced(5.f, 5.f)};
    graph.drawGrid(reverbLab::mint.withAlpha(.15f));
    graph.curve([](float) { return .5f; }, reverbLab::mint.withAlpha(.4f));
    if (!result.signal) return;

    juce::Path trace;
    for (int lag = -range; lag <= range; ++lag)
    {
        const auto value = result.correlation[static_cast<size_t>(lag + AlignmentMeter::radius)];
        const float x = graph.area.getCentreX() + graph.area.getWidth() * .5f * lag / range;
        const float y = graph.area.getCentreY() - graph.area.getHeight() * .5f * value;
        if (lag == -range) trace.startNewSubPath(x, y);
        else trace.lineTo(x, y);
    }
    g.setColour(reverbLab::mint);
    g.strokePath(trace, juce::PathStrokeType(1.5f));
    if (std::abs(result.peak) >= .35f && !result.ambiguous)
        graph.marker(.5f + .5f * result.delay / range, .5f + .5f * result.peak, reverbLab::amber);
}
}

juce::AudioProcessorEditor* PhaseAlign::createEditor()
{
    auto display = std::make_unique<PluginGraph>("Input correlation", [this](const PluginGraph::Plot& plot) {
        const auto preview = audition.displayValues();
        const EffectControlValues values {preview ? preview->data() : nullptr};
        const auto span = juce::roundToInt(values.get(range));
        drawMeasurement(plot, span, meter.measure(span));
    });
    display->setGridVisible(false);
    auto* editor = new EffectEditor(*this, "Phase Align",
        "Measure the input pair. In Correct mode, positive offsets delay the left channel.",
        nullptr, {}, std::move(display));
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
    editor->setChoiceIcon(*mode, drawMode);
    editor->setChoiceIcon(*polarity, drawPolarity);
    return addEffectPresets(editor, *this, "Phase Align presets", factory, groups, audition);
}
}
