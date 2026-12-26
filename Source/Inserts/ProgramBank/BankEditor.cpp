#include "ProgramBank.h"

namespace studio
{
namespace
{
constexpr std::array<const char*, 16> categories {
    "Piano", "Tuned percussion", "Organs", "Guitars", "Basses", "Strings", "Ensemble", "Brass",
    "Reeds", "Winds", "Leads", "Pads", "Textures", "Plucked and folk", "Percussive", "Effects"
};

const auto& library()
{
    static const auto patches = [] {
        std::array<FactoryEffectPreset<6>, 128> list {};
        for (size_t i = 0; i < list.size(); ++i)
            list[i] = {programBank::programs[i].name, i / 8, {static_cast<float>(i + 1), 50, 100, 100, 65, -3}};
        return list;
    }();
    return patches;
}

void drawDisplay(const PluginGraph::Plot& plot, const programBank::Display& meter, int fallback)
{
    auto& g = plot.graphics;
    auto bounds = plot.area.toNearestInt();
    const auto focus = meter.focus.load(std::memory_order_relaxed);
    const auto selected = focus < 0 ? -1 : meter.programs[static_cast<size_t>(focus)].load(std::memory_order_relaxed);
    const auto patch = selected < 0 ? fallback : selected;
    const auto drums = focus == 9;
    const auto mint = reverbLab::mint;
    const auto amber = reverbLab::amber;
    auto heading = bounds.removeFromTop(42);
    g.setColour(amber);
    g.setFont(juce::FontOptions(28.f, juce::Font::bold));
    const auto number = juce::String(patch + 1).paddedLeft('0', 3);
    const auto title = drums ? tr("Percussion") :
        number + "   " + tr(programBank::programs[static_cast<size_t>(patch)].name);
    g.drawFittedText(title, heading.removeFromLeft(heading.getWidth() * 2 / 3), juce::Justification::centredLeft, 1);
    g.setColour(mint);
    g.setFont(juce::FontOptions(15.f, juce::Font::bold));
    g.drawFittedText(drums ? tr("Channel 10") : tr(categories[static_cast<size_t>(patch / 8)]),
                     heading, juce::Justification::centredRight, 1);
    const auto metadata = bounds.removeFromTop(21);
    if (drums || patch != fallback)
    {
        const auto current = tr("Default") + "   " + juce::String(fallback + 1).paddedLeft('0', 3);
        g.setFont(juce::FontOptions(13.f));
        g.drawFittedText(current, metadata, juce::Justification::centredLeft, 1);
    }
    bounds.removeFromTop(12);

    const auto pitch = bounds.getWidth() / 16.f;
    const auto height = std::max(1.f, bounds.getHeight() - 30.f);
    for (int i = 0; i < 16; ++i)
    {
        const auto active = i == focus;
        const auto colour = active ? amber : mint;
        const auto level = meter.levels[static_cast<size_t>(i)].load(std::memory_order_relaxed);
        const auto db = juce::Decibels::gainToDecibels(level, -54.f);
        const auto extent = std::clamp((db + 54.f) / 48.f, 0.f, 1.f);
        const auto centre = bounds.getX() + (i + .5f) * pitch;
        juce::Rectangle<float> rail(centre - .28f * pitch, static_cast<float>(bounds.getY()), .56f * pitch, height);
        g.setColour(colour.withAlpha(active ? .25f : .11f));
        g.fillRoundedRectangle(rail, 3.f);
        g.setColour(colour);
        g.fillRoundedRectangle(rail.removeFromBottom(std::max(2.f, height * extent)), 2.f);
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        g.drawText(juce::String(i + 1), juce::Rectangle<float>(centre - pitch * .5f, bounds.getBottom() - 25.f,
                   pitch, 25.f), juce::Justification::centred);
    }
}
}

juce::AudioProcessorEditor* ProgramBank::createEditor()
{
    auto graph = std::make_unique<PluginGraph>("MIDI channels", [this](const auto& plot) {
        const auto edit = audition.displayValues();
        const EffectControlValues controls {edit ? edit->data() : nullptr};
        drawDisplay(plot, engine.display(), juce::roundToInt(controls.get(program)) - 1);
    });
    graph->setGridVisible(false);
    auto* editor = new EffectEditor(*this, name, "Program changes select a sound per channel. Channel 10 plays percussion.",
                                     nullptr, {}, std::move(graph));
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow);
    addEffectPresets(editor, *this, "Program Bank presets", library(), categories, audition);
    editor->hidePresetName();
    return editor;
}
}
