#include "BandImage.h"

namespace studio
{
namespace
{
constexpr std::array groups {"Balance", "Spread", "Focus"};
constexpr std::array factory {
    FactoryEffectPreset<8>{"Original Image", 0, {100, 100, 100, 100, 180, 1200, 4800, 0}},
    FactoryEffectPreset<8>{"Centred Bass", 0, {0, 100, 100, 100, 160, 1200, 4800, 0}},
    FactoryEffectPreset<8>{"Stable Foundation", 0, {30, 85, 105, 110, 210, 900, 5600, 0}},
    FactoryEffectPreset<8>{"Open Ceiling", 1, {85, 100, 115, 150, 170, 1250, 6400, 0}},
    FactoryEffectPreset<8>{"Wide Horizon", 1, {45, 105, 145, 165, 190, 980, 5100, 0}},
    FactoryEffectPreset<8>{"Room Around the Voice", 1, {65, 135, 80, 142, 200, 1100, 3900, 0}},
    FactoryEffectPreset<8>{"Near Field", 2, {20, 60, 72, 90, 170, 1000, 5400, 0}},
    FactoryEffectPreset<8>{"Narrow Centre", 2, {80, 45, 55, 95, 240, 1600, 4500, 0}},
    FactoryEffectPreset<8>{"Mono Check", 2, {0, 0, 0, 0, 180, 1200, 4800, 0}}
};

void drawMeter(juce::Graphics& g, juce::Rectangle<float> bounds, float rms, juce::Colour colour)
{
    const auto db = juce::Decibels::gainToDecibels(rms, -90.f);
    g.setColour(colour);
    g.drawText(db <= -90 ? juce::String("--") : juce::String(db, 1),
               bounds.removeFromBottom(20.f), juce::Justification::centred);
    auto bar = bounds.reduced(0.f, 5.f).withSizeKeepingCentre(24.f, bounds.getHeight() - 10.f);
    g.setColour(colour.withAlpha(.10f));
    g.fillRoundedRectangle(bar, 2.f);
    g.setColour(colour);
    const auto height = std::clamp((db + 60.f) / 66.f, 0.f, 1.f) * bar.getHeight();
    if (height > 0) g.fillRoundedRectangle(bar.removeFromBottom(height), 2.f);
}

void drawBand(juce::Graphics& g, juce::Rectangle<float> cell, const juce::String& name, const juce::String& limits,
              BandImage::Level level, bool solo)
{
    if (solo)
    {
        g.setColour(reverbLab::amber.withAlpha(.10f));
        g.fillRoundedRectangle(cell.reduced(4.f, 0.f), 5.f);
    }
    g.setColour(solo ? reverbLab::amber : reverbLab::mint);
    g.setFont(juce::FontOptions(15.f, juce::Font::bold));
    g.drawText(name, cell.removeFromTop(20.f), juce::Justification::centred);
    g.setFont(juce::FontOptions(13.f, juce::Font::bold));
    g.drawText(limits, cell.removeFromTop(18.f), juce::Justification::centred);
    auto meters = cell.withSizeKeepingCentre(116.f, cell.getHeight());
    drawMeter(g, meters.removeFromLeft(58.f), level.stereo, reverbLab::mint);
    drawMeter(g, meters, level.side, reverbLab::amber);
}
}

juce::AudioProcessorEditor* BandImage::createEditor()
{
    auto display = std::make_unique<PluginGraph>("Stereo and side RMS (dBFS)", [this](const PluginGraph::Plot& plot) {
        const auto preview = audition.displayValues();
        const EffectControlValues values {preview ? preview->data() : nullptr};
        const auto edges = splits(values);
        const auto selected = values.get(listen);
        auto area = plot.area;
        const auto cellWidth = area.getWidth() / 4;
        for (int i = 0; i < 4; ++i)
        {
            const auto lower = i == 0 ? 0 : juce::roundToInt(edges[static_cast<size_t>(i - 1)]);
            const auto limits = i == 3 ? juce::String(lower) + " Hz +"
                                       : juce::String(lower) + " - " + juce::String(juce::roundToInt(edges[static_cast<size_t>(i)])) + " Hz";
            drawBand(plot.graphics, area.removeFromLeft(cellWidth), listen->choices[i + 1],
                     limits, level(static_cast<size_t>(i)), selected == i + 1);
        }
    });
    display->setGridVisible(false);
    auto* editor = new EffectEditor(*this, "Band Image",
        "Adjust side gain by band. Mint meters show stereo level. Amber meters show side level.",
        nullptr, {}, std::move(display));
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible, instrumentPanel::SpaceControls::groupGap, 5);
    editor->setChoiceIcon(*listen, [](juce::Graphics& g, int choice) {
        for (int band = 0; band < 4; ++band)
        {
            const float height = choice == 0 || choice == band + 1 ? 16.f : 4.f;
            g.fillRoundedRectangle(-9.f + 5.f * band, 8.f - height, 3.f, height, 1.f);
        }
    });
    return addEffectPresets(editor, *this, "Band Image presets", factory, groups, audition);
}
}
