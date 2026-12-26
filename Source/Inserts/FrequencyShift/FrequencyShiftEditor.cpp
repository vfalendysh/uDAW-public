#include "FrequencyShift.h"

namespace studio
{
namespace
{
juce::String frequencyText(float value)
{
    return juce::String(value, std::abs(value - std::round(value)) < .001f ? 0 : 2);
}

void drawFrequencyMap(const PluginGraph::Plot& plot, float hz)
{
    using reverbLab::mint;
    using reverbLab::amber;
    auto& g = plot.graphics;
    auto area = plot.area.reduced(0, 6);
    auto caption = area.removeFromTop(32);
    g.setColour(mint);
    g.setFont(juce::FontOptions(14.f, juce::Font::bold));
    g.drawText(tr("Input"), caption.removeFromLeft(88), juce::Justification::centredLeft);
    g.drawText(tr("Shifted"), caption.removeFromRight(88), juce::Justification::centredRight);
    g.setColour(amber);
    g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 22.f, juce::Font::bold));
    g.drawText((hz > 0 ? "+" : "") + frequencyText(hz) + " Hz", caption, juce::Justification::centred);

    constexpr std::array inputs {400.f, 800.f, 1200.f, 1600.f};
    const float rowHeight = area.getHeight() / inputs.size();
    const auto ruler = area.reduced(88, 0);
    const auto position = [ruler](float f) { return ruler.getX() + ruler.getWidth() * f / 2800.f; };
    g.setColour(mint.withAlpha(.13f));
    for (int tick = 0; tick <= 14; ++tick)
        g.drawVerticalLine(juce::roundToInt(position(tick * 200.f)), ruler.getY(), ruler.getBottom());

    g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 16.f, juce::Font::bold));
    for (const float input : inputs)
    {
        // Real-valued output mirrors tones shifted through 0 Hz.
        const float shifted = std::abs(input + hz);
        auto row = area.removeFromTop(rowHeight);
        const float y = row.getCentreY(), from = position(input), to = position(shifted);
        g.setColour(mint);
        g.drawText(frequencyText(input), row.removeFromLeft(80), juce::Justification::centredLeft);
        g.setColour(amber);
        g.drawText(frequencyText(shifted), row.removeFromRight(80), juce::Justification::centredRight);
        g.setColour(mint.withAlpha(.25f));
        g.drawHorizontalLine(juce::roundToInt(y), ruler.getX(), ruler.getRight());
        g.setColour(mint);
        g.drawEllipse(from - 5, y - 5, 10, 10, 1.5f);
        g.setColour(amber);
        if (std::abs(from - to) > 24)
        {
            const float direction = to > from ? 1.f : -1.f;
            g.drawArrow({from + 7 * direction, y, to - 7 * direction, y}, 1.4f, 7, 6);
        }
        g.fillRoundedRectangle(to - 2.f, y - 9, 4.f, 18, 2.f);
    }
}
}

juce::AudioProcessorEditor* FrequencyShift::createEditor()
{
    static constexpr std::array groups {"Up", "Down", "Motion"};
    static constexpr std::array factory {
        FactoryEffectPreset<3>{"Lift Fifty", 0, {50, 0, 100}},
        FactoryEffectPreset<3>{"Glass Strikes", 0, {237, 0, 85}},
        FactoryEffectPreset<3>{"Silver Bells", 0, {612, 0, 65}},
        FactoryEffectPreset<3>{"Drop Fifty", 1, {-50, 0, 100}},
        FactoryEffectPreset<3>{"Low Chimes", 1, {-135, 0, 80}},
        FactoryEffectPreset<3>{"Slow Orbit", 2, {0, .35f, 43}},
        FactoryEffectPreset<3>{"Downward Drift", 2, {0, -1.2f, 35}},
        FactoryEffectPreset<3>{"Restless Air", 2, {0, 4.6f, 40}}
    };
    auto display = std::make_unique<PluginGraph>("Example tones (Hz)", [this](const PluginGraph::Plot& plot) {
        const auto preview = audition.displayValues();
        drawFrequencyMap(plot, offset({preview ? preview->data() : nullptr}));
    });
    display->setGridVisible(false);
    display->setComponentID("frequency-shift-map");
    auto* editor = new EffectEditor(*this, "Frequency Shift",
        "Move every tone by the same number of hertz. Blend small shifts with the original to create slow beating.",
        nullptr, {}, std::move(display));
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow);
    return addEffectPresets(editor, *this, "Frequency Shift presets", factory, groups, audition);
}
}
