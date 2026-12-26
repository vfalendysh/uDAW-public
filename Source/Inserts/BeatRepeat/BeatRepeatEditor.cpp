#include "BeatRepeat.h"
#include "../../Shared/Ui/TimingIcons.h"
#include "../../Shared/Ui/TriggerPad.h"

namespace studio
{
namespace
{
constexpr std::array groups {"Rolls", "Cuts", "Fades"};
constexpr std::array factory {
    FactoryEffectPreset<7>{"Running Start", 0, {1, 2, 0, 100, 12, 3, 100}},
    FactoryEffectPreset<7>{"Long Run", 0, {1, 0, 0, 100, 0, 6, 100}},
    FactoryEffectPreset<7>{"Snare Rush", 0, {1, 4, 0, 80, 3, 1, 96}},
    FactoryEffectPreset<7>{"Quick Tremor", 0, {1, 5, 0, 65, 5, 2, 84}},
    FactoryEffectPreset<7>{"Sixteenth Hold", 1, {0, 4, 0, 0, 0, 2, 100}},
    FactoryEffectPreset<7>{"Dotted Cuts", 1, {0, 3, 0, 0, 0, 5, 100}},
    FactoryEffectPreset<7>{"Short Shards", 1, {0, 6, 0, 18, 0, 1, 86}},
    FactoryEffectPreset<7>{"Falling Behind", 2, {1, 1, 0, 35, 24, 13, 72}},
    FactoryEffectPreset<7>{"Distant Pulse", 2, {1, 2, 0, 0, 30, 18, 48}},
    FactoryEffectPreset<7>{"Last Light", 2, {1, 0, 0, 74, 37, 24, 88}}
};

void drawTriggerMode(juce::Graphics& g, int mode)
{
    if (mode == 0)
    {
        juce::Path gate;
        gate.startNewSubPath(-11.f, 6.f);
        gate.lineTo(-7.f, 6.f);
        gate.lineTo(-7.f, -6.f);
        gate.lineTo(7.f, -6.f);
        gate.lineTo(7.f, 6.f);
        gate.lineTo(11.f, 6.f);
        g.strokePath(gate, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }
    juce::Path once;
    once.addTriangle(-8.f, -8.f, -8.f, 8.f, 5.f, 0.f);
    g.fillPath(once);
    g.fillRoundedRectangle(7.f, -8.f, 2.f, 16.f, 1.f);
}

void drawGridNote(juce::Graphics& g, int index)
{
    // Quarter, dotted and straight eighths through thirty-seconds, then a sixty-fourth.
    const bool dotted = index == 1 || index == 3 || index == 5;
    instrumentPanel::drawNoteIcon(g, (index + 1) / 2, dotted);
}
}

juce::AudioProcessorEditor* BeatRepeat::createEditor()
{
    auto display = std::make_unique<PluginGraph>("Repeat timing and level", [this](const PluginGraph::Plot& plot) {
        const auto preview = audition.displayValues();
        const EffectControlValues values {preview ? preview->data() : nullptr};
        const auto params = settings(values);
        const auto playing = active.load(std::memory_order_relaxed);
        const auto total = params.grid * (8 - 3.5 * params.tighten);
        auto area = plot.area;
        auto& g = plot.graphics;
        g.setColour(reverbLab::amber);
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        g.drawText(division->choices[values.get(division)], area.removeFromTop(18.f), juce::Justification::centredLeft);
        const PluginGraph::Plot graph {g, area.reduced(3.f, 5.f)};
        graph.drawGrid(reverbLab::mint.withAlpha(.16f));
        double start = 0;
        float level = 1;
        for (int i = 0; i < 8; ++i)
        {
            const auto end = start + params.length(i);
            const auto x = static_cast<float>(start / total);
            const auto next = static_cast<float>(end / total);
            const auto colour = i == playing ? reverbLab::amber : reverbLab::mint;
            if (i == playing) graph.band(x, next, colour);
            graph.bar(x, std::max(.04f, .94f * level), colour, 5.f);
            start = end;
            level *= 1 - params.decay;
        }
    });
    display->setGridVisible(false);
    auto* editor = new EffectEditor(*this, "Beat Repeat",
        "Trigger on the grid. Hold repeats until release. Once plays all eight hits.",
        nullptr, {}, std::move(display));
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
    editor->setChoiceIcon(*mode, drawTriggerMode);
    editor->setChoiceIcon(*division, drawGridNote);
    editor->setCustomChoiceSelector(*trigger, std::make_unique<TriggerPad>(*trigger, gate,
        "repeat-trigger", "Launch at the next grid line. In Hold mode, release to return to live audio."), reverbLab::selectorSize);
    return addEffectPresets(editor, *this, "Beat Repeat presets", factory, groups, audition);
}
}
