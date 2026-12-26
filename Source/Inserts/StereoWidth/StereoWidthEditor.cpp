#include "StereoWidth.h"

namespace studio
{
namespace
{
using reverbLab::mint;
using reverbLab::amber;

void drawExpansion(juce::Graphics& g, int choice)
{
    if (choice == 0)
    {
        g.drawEllipse(-8, -8, 16, 16, 1.7f);
        g.drawLine(-6, 6, 6, -6, 1.7f);
    }
    else if (choice == 1)
    {
        g.fillEllipse(-2, -2, 4, 4);
        juce::Path reflections;
        for (float radius : {6.f, 10.f})
            for (float angle : {-.5f, .5f})
                reflections.addCentredArc(0, 0, radius, radius, angle * juce::MathConstants<float>::pi, -.8f, .8f, true);
        g.strokePath(reflections, juce::PathStrokeType(1.7f));
    }
    else
    {
        juce::Path waves;
        for (float y : {-3.f, 3.f})
        {
            waves.startNewSubPath(-10, y);
            waves.cubicTo(-3, y - 12, 3, y + 12, 10, y);
        }
        g.strokePath(waves, juce::PathStrokeType(1.7f));
    }
}

void drawMonitor(juce::Graphics& g, int choice)
{
    if (choice == 0)
    {
        g.drawEllipse(-11, -6, 12, 12, 1.7f);
        g.drawEllipse(-1, -6, 12, 12, 1.7f);
    }
    else
        g.drawEllipse(-7, -7, 14, 14, 1.7f);
}

class ExpansionSelectors final : public juce::Component
{
public:
    ExpansionSelectors(juce::AudioParameterChoice& source, juce::RangedAudioParameter& draft,
                       juce::AudioParameterChoice& listening)
        : mode(source, drawExpansion), monitor(listening, drawMonitor), listen(listening)
    {
        mode.bind(draft);
        monitor.bind(listen);
        addAndMakeVisible(mode);
        addAndMakeVisible(monitor);
    }

    ~ExpansionSelectors() override { listen = 0; }

    int preferredWidth() const
    {
        return mode.preferredWidth() + instrumentPanel::SpaceControls::groupGap + monitor.preferredWidth();
    }

    void resized() override
    {
        auto row = getLocalBounds();
        mode.setBounds(row.removeFromLeft(mode.preferredWidth()));
        monitor.setBounds(row.removeFromRight(monitor.preferredWidth()));
    }

private:
    instrumentPanel::Selector mode, monitor;
    juce::AudioParameterChoice& listen;
};

void drawCorrelation(juce::Graphics& g, juce::Rectangle<float> area,
                     const juce::String& title, std::optional<float> reading)
{
    const auto colour = reading && *reading < 0 ? amber : mint;
    auto heading = area.removeFromTop(28);
    auto value = heading.removeFromRight(90);
    g.setColour(mint);
    g.setFont(juce::FontOptions(15.f, juce::Font::bold));
    g.drawFittedText(title, heading.toNearestInt(), juce::Justification::centredLeft, 1);
    g.setColour(colour);
    g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 22.f, juce::Font::bold));
    const auto number = reading ? (*reading > 0 ? "+" : "") + juce::String(*reading, 2) : juce::String("--");
    g.drawText(number, value, juce::Justification::centredRight);

    area.removeFromTop(6);
    const auto scale = area.removeFromTop(12);
    const float middle = scale.getCentreX();
    g.setColour(amber.withAlpha(.18f));
    g.fillRect(scale.withRight(middle));
    g.setColour(mint.withAlpha(.18f));
    g.fillRect(scale.withLeft(middle));
    for (int tick = 0; tick <= 20; ++tick)
    {
        const float x = scale.getX() + tick * scale.getWidth() / 20;
        g.setColour(mint.withAlpha(tick % 5 == 0 ? .52f : .24f));
        g.drawVerticalLine(juce::roundToInt(x), scale.getY(), scale.getBottom());
    }
    if (reading)
    {
        const float x = middle + .5f * scale.getWidth() * *reading;
        g.setColour(colour.withAlpha(.65f));
        g.fillRect(std::min(x, middle), scale.getY(), std::abs(middle - x), scale.getHeight());
        g.setColour(colour);
        g.fillRoundedRectangle(x - 1.5f, scale.getY() - 3, 3.f, scale.getHeight() + 6, 1.f);
    }
    area.removeFromTop(5);
    const auto labels = area.removeFromTop(16);
    g.setFont(juce::FontOptions(12.f));
    g.setColour(mint.withAlpha(.8f));
    g.drawText("-1", labels, juce::Justification::centredLeft);
    g.drawText("0", labels, juce::Justification::centred);
    g.drawText("+1", labels, juce::Justification::centredRight);
}
}

void StereoWidth::drawMeter(const PluginGraph::Plot& plot) const
{
    auto& g = plot.graphics;
    auto area = plot.area;
    const auto field = area.removeFromLeft(area.getWidth() * .43f);
    const float x = field.getCentreX(), y = field.getCentreY();
    const float radius = .5f * std::min(field.getWidth(), field.getHeight()) - 16;
    if (radius <= 0) return;
    const auto centre = field.getCentre();
    g.setColour(mint.withAlpha(.21f));
    for (int ring = 1; ring <= 4; ++ring)
    {
        const float diameter = radius * ring * .5f;
        g.drawEllipse(juce::Rectangle<float>(diameter, diameter).withCentre(centre), .8f);
    }
    for (int axis = 0; axis < 4; ++axis)
    {
        const auto end = centre.getPointOnCircumference(radius, axis * juce::MathConstants<float>::pi * .25f);
        g.drawLine(end.x, end.y, 2 * x - end.x, 2 * y - end.y, .9f);
    }
    g.setColour(mint.withAlpha(.9f));
    g.setFont(juce::FontOptions(12.f, juce::Font::bold));
    const auto label = [&](const juce::String& name, float dx, float dy) {
        g.drawText(name, juce::Rectangle<float>(44, 16).withCentre({x + dx, y + dy}), juce::Justification::centred);
    };
    const float edge = radius + 10;
    label(tr("Mid"), 0, -edge);
    label(tr("Side"), edge, 0);
    label("L", -edge * .707f, -edge * .707f);
    label("R", edge * .707f, -edge * .707f);

    // Fit the output trace to the scope without changing its aspect ratio.
    std::array<Point, std::tuple_size_v<decltype(scope)>> points;
    float peak = 1.e-8f;
    for (size_t i = 0; i < points.size(); ++i)
    {
        const auto pair = scope[i].load(std::memory_order_relaxed);
        points[i] = pair;
        peak = std::max(peak, pair.x * pair.x + pair.y * pair.y);
    }
    const float scale = radius / std::sqrt(peak);
    g.setColour(mint.withAlpha(.62f));
    for (const auto dot : points)
        if (std::isfinite(dot.x) && std::isfinite(dot.y) && (dot.x != 0 || dot.y != 0))
            g.fillEllipse(x + dot.x * scale - 1, y - dot.y * scale - 1, 2, 2);

    g.setColour(mint.withAlpha(.21f));
    g.drawVerticalLine(juce::roundToInt(area.getX()), area.getY(), area.getBottom());
    area.removeFromLeft(24);
    area.removeFromRight(6);
    const float height = std::min(area.getHeight(), 178.f);
    area = area.withSizeKeepingCentre(area.getWidth(), height);
    drawCorrelation(g, area.removeFromTop(height * .5f), tr("Input correlation"), inputCorrelation());
    drawCorrelation(g, area, tr("Output correlation"), outputCorrelation());
}

juce::AudioProcessorEditor* StereoWidth::createEditor()
{
    static constexpr std::array groups {"Reference", "Narrow", "Wide", "Expansion"};
    static constexpr std::array factory {
        FactoryEffectPreset<4>{"Original Image", 0, {100, 0, 0, 40}},
        FactoryEffectPreset<4>{"Mono Check", 0, {0, 0, 0, 40}},
        FactoryEffectPreset<4>{"Close Focus", 1, {35, 0, 0, 40}},
        FactoryEffectPreset<4>{"Tight Room", 1, {75, 0, 0, 40}},
        FactoryEffectPreset<4>{"Open Sides", 2, {120, -1, 0, 40}},
        FactoryEffectPreset<4>{"Broad Stage", 2, {150, -3, 0, 40}},
        FactoryEffectPreset<4>{"Outer Edges", 2, {200, -6, 0, 40}},
        FactoryEffectPreset<4>{"Early Space", 3, {100, 0, 1, 35}},
        FactoryEffectPreset<4>{"Room Wings", 3, {120, -1, 1, 65}},
        FactoryEffectPreset<4>{"Slow Drift", 3, {100, 0, 2, 45}},
        FactoryEffectPreset<4>{"Floating Double", 3, {115, -2, 2, 75}}
    };
    auto display = std::make_unique<PluginGraph>("Output field", [this](const auto& plot) { drawMeter(plot); });
    display->setGridVisible(false);
    display->setComponentID("stereo-width-meter");
    auto* editor = new EffectEditor(*this, "Stereo Width",
        "Add fixed or moving reflections. Monitor in mono without changing the exported mix.",
        nullptr, {}, std::move(display));
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
    auto draft = std::make_shared<PluginParameterDraft<std::array<float, 4>>>(*this);
    auto selectors = std::make_unique<ExpansionSelectors>(*mode, draft->parameter(*mode), monitor);
    const int selectorWidth = selectors->preferredWidth();
    editor->setCustomChoiceSelector(*mode, std::move(selectors), selectorWidth);
    return addEffectPresets(editor, *this, "Stereo Width presets", factory, groups, audition, draft);
}
}
