#include "QuickeningEcho.h"
#include "../../Shared/Ui/TimingIcons.h"

namespace studio
{
namespace
{
constexpr std::array groups {"Rising", "Falling", "Rhythm"};
constexpr std::array factory {
    FactoryEffectPreset<6>{"Skipping Stones", 0, {2, 250, 75, 2, 65, 42}},
    FactoryEffectPreset<6>{"Bell Ladder", 0, {3, 375, 85, 3, 83, 49}},
    FactoryEffectPreset<6>{"Up the Spiral", 0, {4, 500, 62, 5, 74, 58}},
    FactoryEffectPreset<6>{"Glass Flecks", 0, {0, 112, 80, 6, 51, 33}},
    FactoryEffectPreset<6>{"Deepening Steps", 1, {2, 250, 81, -2, 70, 45}},
    FactoryEffectPreset<6>{"Sunken Bells", 1, {4, 500, 76, -3, 79, 54}},
    FactoryEffectPreset<6>{"Low Tide", 1, {0, 460, 91, -1, 56, 37}},
    FactoryEffectPreset<6>{"Gravity Well", 1, {3, 375, 57, -5, 88, 51}},
    FactoryEffectPreset<6>{"Tightening Roll", 2, {1, 125, 66, 0, 86, 48}},
    FactoryEffectPreset<6>{"Elastic Slap", 2, {0, 86, 87, 0, 58, 35}},
    FactoryEffectPreset<6>{"Halving Time", 2, {4, 500, 50, 0, 82, 55}}
};

void drawInterval(juce::Graphics& g, int value)
{
    if (value == 0) return instrumentPanel::drawFreeTimeIcon(g);
    constexpr std::array flags {0, 2, 1, 1, 0};
    instrumentPanel::drawNoteIcon(g, flags[static_cast<size_t>(value)], value == 3);
}

void drawTaps(const PluginGraph::Plot& plot, const quickening::Pattern& pattern, float feedback)
{
    auto& g = plot.graphics;
    const auto delays = pattern.delays();
    const auto area = plot.area.reduced(16.f, 0.f);
    const auto axis = area.getBottom() - 2.f;
    g.setFont(juce::FontOptions(13.f, juce::Font::bold));
    g.setColour(reverbLab::mint);
    g.drawText(juce::String(juce::roundToInt(delays.front() * 1000)) + " ms",
               area.getX(), area.getY(), 70.f, 18.f, juce::Justification::centredLeft);
    g.setColour(reverbLab::mint.withAlpha(.4f));
    g.drawLine(area.getX(), axis, area.getRight(), axis);
    g.drawLine(area.getX(), axis - 8.f, area.getX(), axis, 2.f);
    float level = 1;
    for (size_t i = 0; i < delays.size(); ++i)
    {
        const auto x = area.getX() + area.getWidth() * static_cast<float>(delays[i] / delays.back());
        const auto height = level * (area.getHeight() - 24.f);
        const auto shift = juce::roundToInt(pattern.semitones * static_cast<float>(i + 1));
        const auto caption = (shift > 0 ? "+" : "") + juce::String(shift);
        g.setColour(reverbLab::mint);
        g.fillRoundedRectangle(x - 3, axis - height, 6, height, 2);
        g.setColour(reverbLab::amber.withAlpha(level > 0 ? 1.f : .35f));
        g.drawText(caption, x - 16.f, axis - height - 20.f, 32.f, 18.f, juce::Justification::centred);
        level *= feedback;
    }
}
}

juce::AudioProcessorEditor* QuickeningEcho::createEditor()
{
    auto display = std::make_unique<PluginGraph>("Echo level and pitch (st)", [this](const PluginGraph::Plot& plot) {
        const auto preview = audition.displayValues();
        const EffectControlValues values {preview ? preview->data() : nullptr};
        drawTaps(plot, pattern(values, displayBpm.load(std::memory_order_relaxed)), values.get(feedback) * .01f);
    });
    auto* editor = new EffectEditor(*this, "Quickening Echo",
        "Four echoes move closer together, stepping up or down in pitch.", nullptr, {}, std::move(display));
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
    editor->setChoiceIcon(*division, drawInterval);
    return addEffectPresets(editor, *this, "Quickening Echo presets", factory, groups, audition);
}
}
