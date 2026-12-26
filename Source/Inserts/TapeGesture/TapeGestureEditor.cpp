#include "TapeGesture.h"
#include "../../Shared/Ui/TimingIcons.h"
#include "../../Shared/Ui/TriggerPad.h"

namespace studio
{
namespace
{
constexpr std::array groups {"Brakes", "Shuttles", "Scratches"};
constexpr std::array factory {
    FactoryEffectPreset<7>{"Soft Landing", 0, {0, 3, 0, 500, 100, 12, 100}},
    FactoryEffectPreset<7>{"Quick Cut", 0, {0, 1, 0, 125, 100, 4, 100}},
    FactoryEffectPreset<7>{"Long Coast", 0, {0, 0, 0, 1650, 100, 54, 100}},
    FactoryEffectPreset<7>{"Half Speed", 1, {1, 3, 0, 500, 50, 15, 100}},
    FactoryEffectPreset<7>{"Double Take", 1, {1, 2, 0, 250, 200, 8, 90}},
    FactoryEffectPreset<7>{"Reverse Slice", 1, {2, 2, 0, 250, 100, 6, 100}},
    FactoryEffectPreset<7>{"Slow Rewind", 1, {2, 4, 0, 1000, 64, 26, 100}},
    FactoryEffectPreset<7>{"Fast Flick", 2, {3, 1, 0, 125, 190, 4, 100}},
    FactoryEffectPreset<7>{"Loose Wrist", 2, {3, 0, 0, 360, 136, 10, 95}},
    FactoryEffectPreset<7>{"Long Pull", 2, {3, 3, 0, 500, 80, 18, 100}}
};

void drawGesture(juce::Graphics& g, int value)
{
    switch (static_cast<tape::Gesture>(value))
    {
        case tape::Gesture::stop: g.fillRoundedRectangle(-7.f, -7.f, 14.f, 14.f, 2.f); break;
        case tape::Gesture::forward: g.drawArrow({-10, 0, 10, 0}, 2, 10, 7); break;
        case tape::Gesture::reverse: g.drawArrow({10, 0, -10, 0}, 2, 10, 7); break;
        case tape::Gesture::scratch:
            g.drawArrow({-10, -4, 10, -4}, 1.6f, 7, 5);
            g.drawArrow({10, 4, -10, 4}, 1.6f, 7, 5);
            break;
    }
}

void drawLength(juce::Graphics& g, int value)
{
    if (value == 0) return instrumentPanel::drawFreeTimeIcon(g);
    if (value == 4) return instrumentPanel::drawHalfNoteIcon(g);
    instrumentPanel::drawNoteIcon(g, 3 - value);
}
}

juce::AudioProcessorEditor* TapeGesture::createEditor()
{
    auto display = std::make_unique<PluginGraph>("Playback speed", [this](const PluginGraph::Plot& plot) {
        const auto preview = audition.displayValues();
        const EffectControlValues values {preview ? preview->data() : nullptr};
        const auto shape = motion(values, displayBpm.load(std::memory_order_relaxed));
        auto area = plot.area;
        auto& g = plot.graphics;
        g.setColour(reverbLab::amber);
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        const auto name = gesture->choices[values.get(gesture)];
        g.drawText(name + "   " + juce::String(juce::roundToInt(shape.seconds * 1000)) + " ms",
                   area.removeFromTop(18.f), juce::Justification::centredLeft);
        const PluginGraph::Plot graph {g, area.reduced(3.f, 4.f)};
        graph.drawGrid(reverbLab::mint.withAlpha(.16f));
        graph.curve([](float) { return .5f; }, reverbLab::mint.withAlpha(.45f));
        const auto trace = [&](float x) {
            return .5f + .225f * static_cast<float>(tape::speedAt(shape.gesture, shape.speed, x));
        };
        graph.curve(trace, reverbLab::mint);
        const auto at = progress.load(std::memory_order_relaxed);
        if (at >= 0)
        {
            graph.band(0, at, reverbLab::mint);
            graph.marker(at, trace(at), reverbLab::amber);
        }
    });
    display->setGridVisible(false);
    auto* editor = new EffectEditor(*this, "Tape Gesture",
        "Trigger a single stroke. Hold Stop to pause until you release.", nullptr, {}, std::move(display));
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
    editor->setChoiceIcon(*gesture, drawGesture);
    editor->setChoiceIcon(*division, drawLength);
    editor->setCustomChoiceSelector(*trigger, std::make_unique<TriggerPad>(*trigger, gate,
        "tape-trigger", "Press to launch. Hold Stop to stay silent until release."), reverbLab::selectorSize);
    return addEffectPresets(editor, *this, "Tape Gesture presets", factory, groups, audition);
}
}
