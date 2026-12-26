#include "TransportControls.h"

namespace studio
{
namespace
{
// A recessed window shared by the main clock and the output level indicator.
void drawGlass(juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto bounds = area.toFloat();
    const float radius = TransportLayout::cornerRadius;
    const auto light = isLightScheme();
    const auto black = juce::Colours::black;
    const auto white = juce::Colours::white;
    const auto glass = background.interpolatedWith(light ? grid : black, light ? 0.13f : 0.52f);
    const auto height = bounds.getHeight();
    juce::ColourGradient bevel(panel.interpolatedWith(black, 0.62f), 0, 0,
                               panel.interpolatedWith(white, light ? 0.90f : 0.48f), 0, height, false);
    bevel.addColour(0.60, grid);
    g.setGradientFill(bevel);
    g.fillRoundedRectangle(bounds, radius);

    juce::ColourGradient lens(glass.interpolatedWith(black, light ? 0.32f : 0.86f), 0, 1,
                             glass.interpolatedWith(accent, 0.04f), 0, height - 1, false);
    lens.addColour(0.14, glass.interpolatedWith(white, light ? 0.18f : 0.07f));
    lens.addColour(0.42, glass.interpolatedWith(white, light ? 0.09f : 0.035f));
    lens.addColour(0.46, glass);
    lens.addColour(0.92, glass);
    g.setGradientFill(lens);
    g.fillRoundedRectangle(bounds.reduced(1.0f), radius - 1.0f);
}

// Seven segments, clockwise from the top with the crossbar last.
// Keep the geometry fixed across ticks so the clock never shifts horizontally.
const auto& digitPaths()
{
    static const auto paths = []
    {
        constexpr int masks[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
        std::array<juce::Path, 10> result;
        for (size_t i = 0; i < result.size(); ++i)
        {
            auto& p = result[i];
            auto horizontal = [&](float y) {
                p.startNewSubPath(1.0f, y);
                p.lineTo(1.8f, y - 0.8f);
                p.lineTo(6.2f, y - 0.8f);
                p.lineTo(7.0f, y);
                p.lineTo(6.2f, y + 0.8f);
                p.lineTo(1.8f, y + 0.8f);
                p.closeSubPath();
            };
            auto vertical = [&](float x, float y) {
                p.startNewSubPath(x, y + 0.35f);
                p.lineTo(x + 0.8f, y + 1.15f);
                p.lineTo(x + 0.8f, y + 4.85f);
                p.lineTo(x, y + 5.65f);
                p.lineTo(x - 0.8f, y + 4.85f);
                p.lineTo(x - 0.8f, y + 1.15f);
                p.closeSubPath();
            };
            const auto mask = masks[i];
            if (mask & 1)  horizontal(1);
            if (mask & 2)  vertical(7, 1);
            if (mask & 4)  vertical(7, 7);
            if (mask & 8)  horizontal(13);
            if (mask & 16) vertical(1, 7);
            if (mask & 32) vertical(1, 1);
            if (mask & 64) horizontal(7);
        }
        return result;
    }();
    return paths;
}

void drawDigits(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& value, juce::Colour ink)
{
    if (area.isEmpty() || value.isEmpty()) return;
    juce::Path digits;
    float x = 0;
    for (const auto c : value)
    {
        if (c >= '0' && c <= '9')
        {
            digits.addPath(digitPaths()[static_cast<size_t>(c - '0')], juce::AffineTransform::translation(x, 0));
            x += 11;
        }
        else if (c == '.' || c == ':')
        {
            digits.addRectangle(x - 0.5f, c == '.' ? 12.0f : 9.0f, 2.0f, 2.0f);
            if (c == ':') digits.addRectangle(x - 0.5f, 3.0f, 2.0f, 2.0f);
            x += 4;
        }
        else if (c == '-')
        {
            digits.addRectangle(x, 6.25f, 6.0f, 1.5f);
            x += 9;
        }
    }
    // Allow long sessions and high bar counts to use narrower digits.
    const auto scale = std::min(1.0f, (area.getWidth() - 2.0f) / std::max(1.0f, x - 3));
    const auto pos = juce::AffineTransform::scale(scale, 1.0f)
                         .translated(area.getX() + 1.0f, static_cast<float>(area.getCentreY() - 7));
    if (!isLightScheme())
    {
        g.setColour(ink.withMultipliedAlpha(0.12f));
        g.fillPath(digits, pos.translated(-1, 0));
        g.fillPath(digits, pos.translated(1, 0));
    }
    g.setColour(ink);
    g.fillPath(digits, pos);
}
}

void TransportClock::paint(juce::Graphics& g)
{
    const auto columns = fields();
    if (tempoOnly || tempoValue.plain)
        drawTransportFrame(g, getLocalBounds(), tempoOnly);
    else
    {
        drawGlass(g, getLocalBounds());
    }
    if (!tempoOnly)
    {
        g.setColour(tempoValue.plain ? grid.brighter(0.15f) : grid);
        for (auto field : {columns.position, columns.elapsed})
            g.drawVerticalLine(field.getRight(), 7.0f, static_cast<float>(getHeight() - 7));
        auto barsArea = columns.position;
        auto timeArea = columns.elapsed;
        drawLabel(g, "BAR.BEAT", barsArea.removeFromTop(11));
        drawLabel(g, countIn > 0 ? "COUNT-IN: " + juce::String(countIn) : juce::String("TIME"), timeArea.removeFromTop(11));
        if (tempoValue.plain)
        {
            g.setFont(valueFont());
            g.setColour(accent);
            g.drawFittedText(bars, barsArea.withTrimmedRight(4), juce::Justification::centredLeft, 1, 0.78f);
            g.setColour(text);
            g.drawFittedText(time, timeArea.withTrimmedRight(4), juce::Justification::centredLeft, 1, 0.78f);
        }
        else
        {
            drawDigits(g, barsArea.withTrimmedRight(4), bars, accent);
            drawDigits(g, timeArea.withTrimmedRight(4), time, text.interpolatedWith(accent, 0.30f));
        }
    }
    drawLabel(g, tempoCaption, columns.tempo.withTrimmedRight(20).withHeight(11));
}

void TransportClock::TempoReadout::paint(juce::Graphics& g)
{
    if (plain || isBeingEdited())
        juce::Label::paint(g);
    else
        drawDigits(g, getLocalBounds(), getText(), accent.withMultipliedAlpha(isEnabled() ? 1.0f : 0.65f));
}

void OutputVolumeFace::paint(juce::Graphics& g)
{
    if (digital) drawGlass(g, getLocalBounds());
    else drawTransportFrame(g, getLocalBounds());
}

void OutputVolumeLook::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float thumb,
                                         float, float, juce::Slider::SliderStyle, juce::Slider& slider)
{
    constexpr int segments = 16;
    const float origin = static_cast<float>(x), end = origin + width;
    const float centre = y + height * 0.5f;
    const float step = width / static_cast<float>(segments);
    const auto unlit = digital ? background.interpolatedWith(grid, 0.55f) : grid.brighter(0.14f);
    for (int i = 0; i < segments; ++i)
    {
        const float start = origin + i * step;
        const float length = std::max(0.5f, step - 1.5f);
        const float size = 3.0f + 5.0f * i / (segments - 1);
        const juce::Rectangle<float> segment(start, centre - size * 0.5f, length, size);
        g.setColour(unlit);
        g.fillRoundedRectangle(segment, 0.8f);
        const auto filled = juce::jlimit(0.0f, length, thumb - start);
        if (filled > 0.0f)
        {
            const auto lit = segment.withWidth(filled);
            if (!digital)
            {
                g.setColour(accent.interpolatedWith(text, 0.18f * i / (segments - 1)));
                g.fillRoundedRectangle(lit, 0.8f);
                continue;
            }
            if (!isLightScheme())
            {
                g.setColour(accent.withAlpha(0.13f));
                g.fillRoundedRectangle(lit.expanded(0.5f, 1.5f), 1.0f);
            }
            g.setGradientFill(juce::ColourGradient(accent.interpolatedWith(text, 0.32f), 0, lit.getY(),
                                                   accent, 0, lit.getBottom(), false));
            g.fillRoundedRectangle(lit, 0.8f);
        }
    }
    const auto cap = juce::Rectangle<float>(4.0f, 13.0f).withCentre({std::clamp(thumb, origin, end), centre});
    g.setColour(background);
    g.fillRoundedRectangle(cap.expanded(1.0f), 2.5f);
    g.setColour(slider.isMouseOverOrDragging() ? accent.brighter(0.4f) : text);
    g.fillRoundedRectangle(cap, 1.5f);
}
}
