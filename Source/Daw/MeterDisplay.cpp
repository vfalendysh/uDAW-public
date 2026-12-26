#include "MeterDisplay.h"
#include "TimelineControls.h"

namespace studio
{
bool MeterTrail::advance(std::array<float, 2> levels, MeterEffect effect, double nowMs)
{
    if (effect != MeterEffect::lightTrail && effect != MeterEffect::shadowTrail && effect != MeterEffect::comet)
    {
        lastMs = -1;
        return false;
    }
    const auto previous = positions;
    const double dt = nowMs - lastMs;
    const auto amount = lastMs < 0 || dt < 0 || dt > 500 ? 1.0f :
        static_cast<float>(1.0 - std::exp(-dt / (effect == MeterEffect::comet ? 260.0 : 140.0)));
    lastMs = nowMs;
    for (size_t i = 0; i < positions.size(); ++i)
    {
        positions[i] += amount * (levels[i] - positions[i]);
        if (std::abs(positions[i] - levels[i]) < 0.001f) positions[i] = levels[i];
    }
    return previous != positions;
}

juce::Colour meterTint(MeterPalette palette, float position, juce::Colour standard)
{
    if (palette == MeterPalette::standard) return standard;
    if (position >= 0.95f) return juce::Colour(0xffff6766);
    if (position >= 0.80f) return juce::Colour(0xffffbc55);
    const float t = position / 0.80f;
    const auto blend = [t](juce::uint32 from, juce::uint32 to) {
        return juce::Colour(from).interpolatedWith(juce::Colour(to), t);
    };
    switch (palette)
    {
        case MeterPalette::ocean: return blend(0xff67acf2, 0xff32f4bf);
        case MeterPalette::rainbow: return juce::Colour::fromHSV(0.77f - 0.62f * t, 0.76f, 1.0f, 1.0f);
        case MeterPalette::neonBlue: return blend(0xff2754ff, 0xff51faff);
        case MeterPalette::sunset: return blend(0xffb54efa, 0xffff8668);
        case MeterPalette::aurora: return blend(0xff2cf591, 0xffae79ff);
        default: return standard;
    }
}

void paintMeterEffect(juce::Graphics& g, juce::Rectangle<float> lane, bool vertical, float level, float previous,
                      MeterAppearance style)
{
    const auto effect = style.effect;
    if (lane.isEmpty() || (effect == MeterEffect::standard && style.palette != MeterPalette::neonBlue)) return;
    const bool comet = effect == MeterEffect::comet;
    const bool shadow = effect == MeterEffect::shadowTrail;
    const bool trail = comet || shadow || effect == MeterEffect::lightTrail;
    if (level <= 0 && (!trail || previous <= 0)) return;
    const float length = vertical ? lane.getHeight() : lane.getWidth();
    const auto point = [&](float x) {
        return vertical ? juce::Point<float>(lane.getCentreX(), lane.getBottom() - x * length)
                        : juce::Point<float>(lane.getX() + x * length, lane.getCentreY());
    };
    const auto band = [&](float a, float b) {
        const auto span = (b - a) * length;
        return vertical ? juce::Rectangle<float>(lane.getX(), point(b).y, lane.getWidth(), span)
                        : juce::Rectangle<float>(point(a).x, lane.getY(), span, lane.getHeight());
    };
    const auto tint = meterTint(style.palette, level, juce::Colour(0xff9fedb4));
    const auto light = tint.interpolatedWith(juce::Colours::white, 0.64f);
    if (trail && std::abs(level - previous) * length > 0.5f)
    {
        const auto ink = shadow ? juce::Colours::black : light;
        g.setGradientFill(juce::ColourGradient(ink.withAlpha(0.0f), point(previous),
                                               ink.withAlpha(comet ? 0.95f : 0.74f), point(level), false));
        g.fillRect(band(std::min(previous, level), std::max(previous, level)));
    }
    if (level <= 0) return;
    if (effect == MeterEffect::glow || comet || style.palette == MeterPalette::neonBlue)
    {
        for (int i = 1; i <= 5; ++i)
        {
            const float halo = (i * 2.0f) / length;
            g.setColour(tint.withAlpha(0.14f));
            g.fillRect(band(std::max(0.0f, level - halo), std::min(1.0f, level + halo)));
        }
    }
    if (effect != MeterEffect::standard)
    {
        const float width = std::min(1.0f, (comet ? 3.0f : 1.5f) / length);
        const float start = std::clamp(level - width * 0.5f, 0.0f, 1.0f - width);
        g.setColour(light);
        g.fillRect(band(start, start + width));
    }
}

void paintLevelGauge(juce::Graphics& g, juce::Rectangle<int> bounds, const TrackLevels& levels,
                            LevelGaugeStyle style, float railOpacity,
                            std::array<float, 2> peakMarkers, std::array<float, 2> trails,
                            MeterAppearance appearance)
{
    if (bounds.isEmpty())
        return;
    constexpr int segments = 24;
    constexpr juce::uint32 green = 0xff80cc70, amber = 0xffffbc55, hot = 0xffff625d;
    const auto vertical = style == LevelGaugeStyle::vertical;
    const auto continuous = style == LevelGaugeStyle::compact;
    auto housing = bounds.toFloat();
    if (continuous)
    {
        housing = housing.withSizeKeepingCentre(housing.getWidth(), horizontalFaderRailHeight);
        paintFaderRail(g, housing, railOpacity);
    }
    else
    {
        g.setColour(background.darker(0.35f));
        g.fillRoundedRectangle(housing, 2.0f);
    }
    auto cells = housing.reduced(1.0f, continuous ? 0.5f : 1.0f);
    const auto drawLane = [&](juce::Rectangle<float> lane, float peak, float held, float previous) {
        if (continuous)
        {
            const auto y = lane.getCentreY();
            juce::ColourGradient fill(juce::Colour(green), lane.getX(), y, juce::Colour(hot), lane.getRight(), y, false);
            fill.addColour(0.75, juce::Colour(green));
            fill.addColour(0.88, juce::Colour(amber));
            if (appearance.palette != MeterPalette::standard)
            {
                fill = juce::ColourGradient(meterTint(appearance.palette, 0, {}), lane.getX(), y,
                                            meterTint(appearance.palette, 1, {}), lane.getRight(), y, false);
                for (int i = 1; i < 16; ++i)
                    fill.addColour(i / 16.0, meterTint(appearance.palette, i / 16.0f, {}));
            }
            g.setGradientFill(fill);
            g.fillRect(lane.withWidth(lane.getWidth() * meterFraction(peak)));
            paintMeterEffect(g, lane, false, meterFraction(peak), previous, appearance);
            return;
        }
        const auto lit = juce::roundToInt(segments * meterFraction(peak));
        const auto stride = (vertical ? lane.getHeight() : lane.getWidth()) / segments;
        const auto lampLength = std::max(0.0f, stride - 1.0f);
        for (int i = 0; i < segments; ++i)
        {
            const auto colour = meterTint(appearance.palette, i / float(segments - 1),
                                          juce::Colour(i < 19 ? green : i < 22 ? amber : hot));
            const auto lamp = vertical
                ? juce::Rectangle<float>(lane.getX(), lane.getBottom() - (i + 1) * stride + 0.5f, lane.getWidth(), lampLength)
                : juce::Rectangle<float>(lane.getX() + i * stride + 0.5f, lane.getY(), lampLength, lane.getHeight());
            g.setColour(i < lit ? colour : panel.interpolatedWith(colour, 0.22f));
            g.fillRoundedRectangle(lamp, 0.8f);
            if (i < lit)
            {
                g.setColour(colour.brighter(0.32f));
                g.fillRect(lamp.reduced(0.5f, 0.0f).withHeight(std::min(1.0f, lamp.getHeight())));
            }
        }
        paintMeterEffect(g, lane, vertical, meterFraction(peak), previous, appearance);
        if (vertical && held > 0.0f && lane.getHeight() >= 2.0f)
        {
            const auto y = std::clamp(lane.getBottom() - held * lane.getHeight() - 1.0f, lane.getY(), lane.getBottom() - 2.0f);
            g.setColour(held >= 1.0f ? juce::Colour(hot).brighter(0.45f) : juce::Colour(0xfffcf5de));
            g.fillRect(lane.withY(y).withHeight(2.0f));
        }
    };
    if (levels.stereo)
    {
        const auto left = vertical ? cells.removeFromLeft((cells.getWidth() - 1.0f) * 0.5f)
                                   : cells.removeFromTop((cells.getHeight() - 1.0f) * 0.5f);
        drawLane(left, levels.peaks[0], peakMarkers[0], trails[0]);
        drawLane(vertical ? cells.withTrimmedLeft(1.0f) : cells.withTrimmedTop(1.0f), levels.peaks[1], peakMarkers[1], trails[1]);
    }
    else
        drawLane(cells, levels.maximum(), peakMarkers[0], trails[0]);
}

void MeterPreview::setStyle(MeterAppearance style)
{
    appearance = style;
    trail = {};
    repaint();
}

void MeterPreview::visibilityChanged()
{
    if (isShowing()) startTimerHz(30);
    else stopTimer();
}

void MeterPreview::timerCallback()
{
    if (!isShowing()) { stopTimer(); return; }
    const auto ms = juce::Time::getMillisecondCounterHiRes();
    for (size_t i = 0; i < peaks.size(); ++i)
    {
        const auto phase = static_cast<float>(std::fmod(ms / 1150.0 + i * 0.14, 1.0));
        peaks[i] = juce::Decibels::decibelsToGain(-2.0f - 35.0f * std::abs(phase * 2.0f - 1.0f));
    }
    trail.advance({meterFraction(peaks[0]), meterFraction(peaks[1])}, appearance.effect, ms);
    repaint();
}

void MeterPreview::paint(juce::Graphics& g)
{
    if (isShowing() && !isTimerRunning()) startTimerHz(30);
    paintLevelGauge(g, getLocalBounds(), {peaks, true}, LevelGaugeStyle::horizontal, 1.0f, {}, trail.positions, appearance);
}
}
