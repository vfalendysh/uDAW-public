#include "MasterVisualizer.h"

namespace studio
{
void MasterVisualizer::caption(juce::Graphics& g, const juce::String& value, juce::Rectangle<int> bounds,
                    juce::Colour colour, float size)
{
    g.setColour(colour);
    // Keep axis and loudness captions legible even on the shortest timeline cards.
    const auto height = std::max(size, 11.0f);
    g.setFont(juce::FontOptions(height));
    g.drawFittedText(value, bounds, juce::Justification::centred, 1, 0.88f);
}

void MasterVisualizer::glass(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour tint)
{
    const auto black = juce::Colour(0xff080c15);
    g.setGradientFill(juce::ColourGradient::vertical(black, black.interpolatedWith(tint, 0.10f), area));
    g.fillRoundedRectangle(area, 4.0f);
    g.setColour(tint.withAlpha(0.25f));
    g.drawRoundedRectangle(area.reduced(0.5f), 4.0f, 1.0f);
}

void MasterVisualizer::glow(juce::Graphics& g, const juce::Path& path, juce::Colour colour)
{
    g.setColour(colour.withMultipliedAlpha(0.14f));
    g.strokePath(path, juce::PathStrokeType(5.5f, juce::PathStrokeType::curved));
    g.setColour(colour);
    g.strokePath(path, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved));
}

juce::Colour MasterVisualizer::meterColour(float fraction)
{
    if (meterAppearance.palette != MeterPalette::standard)
        return meterTint(meterAppearance.palette, fraction, cool);
    if (fraction >= 0.95f) return juce::Colour(0xffff6766);
    if (fraction >= 0.80f) return warm;
    return cool.interpolatedWith(mint, fraction / 0.80f);
}

void MasterVisualizer::ledStrip(juce::Graphics& g, juce::Rectangle<float> track, float level, int count, float previous)
{
    glass(g, track, cool);
    track.reduce(3.0f, 3.0f);
    const auto stride = track.getWidth() / count;
    const auto lit = juce::roundToInt(count * level);
    for (int i = 0; i < count; ++i)
    {
        const auto led = juce::Rectangle<float>(track.getX() + i * stride, track.getY(),
            std::max(0.5f, stride - 1.0f), track.getHeight());
        const auto base = meterColour(static_cast<float>(i) / (count - 1));
        const auto colour = base.withMultipliedBrightness(i < lit ? 1.0f : 0.23f);
        g.setGradientFill(juce::ColourGradient::vertical(colour.brighter(0.18f), colour.darker(0.52f), led));
        g.fillRoundedRectangle(led, 1.0f);
    }
    paintMeterEffect(g, track, false, level, previous, meterAppearance);
}

void MasterVisualizer::led(juce::Graphics& g, juce::Point<float> position, juce::Colour colour, bool lit)
{
    if (lit)
    {
        g.setColour(colour.withAlpha(0.16f));
        g.fillEllipse(juce::Rectangle<float>(12, 12).withCentre(position));
    }
    const auto bulb = juce::Rectangle<float>(6, 6).withCentre(position);
    const auto light = colour.withMultipliedBrightness(lit ? 1.0f : 0.22f);
    g.setGradientFill(juce::ColourGradient::vertical(light.brighter(0.28f), light.darker(0.55f), bulb));
    g.fillEllipse(bulb);
}

void MasterVisualizer::drawLevels(juce::Graphics& g, juce::Rectangle<int> area) const
{
    auto rows = fixed ? area : area.withSizeKeepingCentre(area.getWidth(), std::min(100, area.getHeight()));
    const auto rowHeight = fixed ? (rows.getHeight() - 18) / 2 : 33;
    for (int channel = 0; channel < 2; ++channel)
    {
        auto row = rows.removeFromTop(rowHeight);
        caption(g, channel == 0 ? "L" : "R", row.removeFromLeft(20), mint, 13);
        auto value = row.removeFromRight(43);
        caption(g, levelText(peak[channel]), value, peak[channel] >= 1 ? red : (fixed ? colourPalettes.front().foreground : text));
        const auto track = row.reduced(0, fixed ? std::max(2, rowHeight / 8) : 5).toFloat();
        ledStrip(g, track, unit(db(peak[channel])), 36, trail.positions[channel]);
        const auto x = track.getX() + 3 + unit(db(rms[channel])) * (track.getWidth() - 6);
        if (!fixed || rms[channel] > threshold)
        {
            g.setColour(juce::Colour(0xffe6ffff));
            g.fillRoundedRectangle(x - 1, track.getY() + 2, 2, track.getHeight() - 4, 1);
        }
    }
    auto scale = rows.withTrimmedLeft(25).withTrimmedRight(48);
    for (const auto tick : {-60, -48, -36, -24, -12, 0})
    {
        if (fixed && scale.getWidth() < 120 && tick != -60 && tick != -24 && tick != 0) continue;
        const auto x = scale.getX() + juce::roundToInt(scale.getWidth() * unit(static_cast<float>(tick)));
        g.setColour(secondary.withAlpha(0.55f));
        g.drawVerticalLine(x, static_cast<float>(scale.getY()), scale.getY() + 4.0f);
        caption(g, juce::String(tick), juce::Rectangle<int>(22, 14).withCentre({x, scale.getY() + 11}), secondary, 10);
    }
}

void MasterVisualizer::drawVu(juce::Graphics& g, juce::Rectangle<int> area) const
{
    const auto ink = vintageMeterInk, overload = vintageMeterNeedle;
    constexpr auto gap = 12;
    const auto width = (area.getWidth() - gap) / 2;
    for (int channel = 0; channel < 2; ++channel)
    {
        auto bezel = area.removeFromLeft(width).toFloat().reduced(1.0f, 3.0f);
        area.removeFromLeft(gap);
        bezel = bezel.withSizeKeepingCentre(bezel.getWidth(),
            std::min(bezel.getHeight(), bezel.getWidth() * vintageMeterHeightToWidth));
        const auto meter = paintVintageMeterHousing(g, bezel);
        const auto face = meter.paper;
        const VintageMeterSweep geometry(meter);
        const auto labelSize = std::clamp(face.getHeight() * 0.13f, 8.0f, 12.0f);
        const juce::Font scaleFont{juce::FontOptions(labelSize)};
        const auto point = [&](float reading, float reach) {
            return geometry.point(juce::jmap(reading, -20.0f, 3.0f, -1.0f, 1.0f), reach);
        };
        juce::Path sweep;
        sweep.startNewSubPath(point(-20, 1));
        for (int i = -39; i <= 6; ++i) sweep.lineTo(point(i * 0.5f, 1));
        g.setColour(ink.withAlpha(0.65f));
        g.strokePath(sweep, juce::PathStrokeType(1.0f));
        juce::Path hot;
        hot.startNewSubPath(point(0, 1));
        for (int i = 1; i <= 12; ++i) hot.lineTo(point(i * 0.25f, 1));
        g.setColour(overload);
        g.strokePath(hot, juce::PathStrokeType(3.0f));
        for (int tick = -20; tick <= 3; ++tick)
        {
            const auto major = tick % 5 == 0 || tick == 3;
            const auto mark = static_cast<float>(tick);
            const auto tip = point(mark, 1);
            g.setColour(tick >= 0 ? overload : ink);
            g.drawLine({point(mark, major ? 0.87f : 0.94f), tip}, major ? 1.2f : 0.7f);
            if (major && tick != -15)
            {
                const auto number = tick > 0 ? juce::String("+3") : juce::String(tick);
                const auto textWidth = juce::GlyphArrangement::getStringWidth(scaleFont, number) + 1.0f;
                const auto textHeight = scaleFont.getHeight();
                g.setFont(scaleFont);
                g.drawText(number, geometry.labelBounds(tip, textWidth, textHeight), juce::Justification::centred, false);
            }
        }
        g.setFont(juce::FontOptions(std::clamp(face.getHeight() * 0.19f, 10.0f, 18.0f), juce::Font::bold));
        g.setColour(ink);
        g.drawText("VU", face.withHeight(18).withCentre({face.getCentreX(), face.getY() + face.getHeight() * 0.73f}),
                   juce::Justification::centred);
        {
            juce::Graphics::ScopedSaveState dialGlass(g);
            g.reduceClipRegion(face.getSmallestIntegerContainer().reduced(1));
            const auto tip = point(vu[channel], 0.99f);
            const auto pivot = geometry.pivot;
            g.setColour(juce::Colours::black.withAlpha(0.24f));
            g.drawLine({pivot.translated(1.5f, 1.1f), tip.translated(1.5f, 1.1f)}, 1.7f);
            g.setColour(overload);
            g.drawLine({pivot, tip}, 1.45f);
            paintVintageMeterGlass(g, face);
        }
        const auto label = meter.lip.getSmallestIntegerContainer().reduced(8, 0);
        caption(g, channel == 0 ? "L" : "R", label.withWidth(18), secondary, 11);
    }
}

juce::String MasterVisualizer::levelText(float gain)
{
    return gain > threshold ? juce::String(db(gain), 1) :
        juce::String::charToString(0x2212) + juce::String::charToString(0x221e);
}

void MasterVisualizer::drawPeaks(juce::Graphics& g, juce::Rectangle<int> area) const
{
    auto readout = fixed ? area : area.withSizeKeepingCentre(area.getWidth(), std::min(119, area.getHeight()));
    const auto width = (readout.getWidth() - 8) / 2;
    for (int channel = 0; channel < 2; ++channel)
    {
        auto card = readout.removeFromLeft(width);
        readout.removeFromLeft(8);
        const auto tint = held[channel] >= 1 ? red : warm;
        glass(g, card.toFloat(), tint);
        card.reduce(7, 4);
        auto top = card.removeFromTop(16);
        caption(g, channel == 0 ? "L" : "R", top.removeFromLeft(16), tint, 12);
        led(g, top.removeFromRight(12).getCentre().toFloat(), red, held[channel] >= 1);
        auto bar = card.removeFromBottom(fixed ? std::clamp(card.getHeight() / 5, 12, 42) : 16);
        ledStrip(g, bar.toFloat(), unit(db(peak[channel])), 20, trail.positions[channel]);
        auto value = card.removeFromTop(card.getHeight() - 16);
        g.setColour(tint.brighter(0.13f));
        g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(),
            std::clamp(value.getHeight() * 0.72f, 14.0f, 38.0f), juce::Font::bold));
        g.drawFittedText(levelText(held[channel]), value, juce::Justification::centred, 1, 0.68f);
        caption(g, tr("Peak") + "  " + levelText(peak[channel]), card, secondary, 12);
    }
}
}
