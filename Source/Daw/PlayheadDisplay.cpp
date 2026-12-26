#include "PlayheadDisplay.h"
#include "TimelineControls.h"
#include <algorithm>
#include <cmath>

namespace studio
{
float PlayheadFade::curve(double elapsedMs)
{
    const auto t = static_cast<float>(std::clamp(elapsedMs / durationMs, 0.0, 1.0));
    return t * t * (3.0f - 2.0f * t);
}

float PlayheadFade::update(bool playing, double nowMs)
{
    const float amount = curve(nowMs - changedAt);
    const float current = running ? initial + (1.0f - initial) * amount : initial * (1.0f - amount);
    if (playing != running)
    {
        // Reverse from the current opacity on a quick pause/resume.
        initial = current;
        changedAt = nowMs;
        running = playing;
    }
    return current;
}

static juce::Colour playheadInk(PlayheadColour colour)
{
    // Use a darker variant of each hue against light arrangement backgrounds.
    switch (colour)
    {
        case PlayheadColour::red: return juce::Colour(isLightScheme() ? 0xffb8172a : 0xffff596c);
        case PlayheadColour::orange: return juce::Colour(isLightScheme() ? 0xffb44108 : 0xffff913f);
        case PlayheadColour::yellow: return juce::Colour(isLightScheme() ? 0xff876100 : 0xffffdc42);
        case PlayheadColour::green: return juce::Colour(isLightScheme() ? 0xff08743a : 0xff61ed81);
        case PlayheadColour::cyan: return juce::Colour(isLightScheme() ? 0xff006e80 : 0xff35ecff);
        case PlayheadColour::blue: return juce::Colour(isLightScheme() ? 0xff184bca : 0xff5f96ff);
        case PlayheadColour::violet: return juce::Colour(isLightScheme() ? 0xff7022c2 : 0xffbd89ff);
        case PlayheadColour::pink: return juce::Colour(isLightScheme() ? 0xffaa116c : 0xffff71c4);
        case PlayheadColour::monochrome: return isLightScheme() ? juce::Colours::black : juce::Colours::white;
        default: return accent;
    }
}

juce::Rectangle<int> playheadBounds(int x, int height, PlayheadStyle style, int lineWidth)
{
    const juce::Rectangle<int> line(x, 0, lineWidth, height);
    switch (style)
    {
        case PlayheadStyle::bold: return line.expanded(1, 0);
        case PlayheadStyle::glow: return line.expanded(9, 0);
        case PlayheadStyle::lightTrail:
        case PlayheadStyle::shadowTrail: return line.withLeft(x - 34);
        case PlayheadStyle::comet: return line.withLeft(x - 64).withRight(line.getRight() + 5);
        default: return line;
    }
}

void paintPlayhead(juce::Graphics& g, int x, int height, PlayheadAppearance appearance, int lineWidth)
{
    const auto [style, colour, intensity] = appearance;
    const auto bounds = playheadBounds(x, height, style, lineWidth);
    if (!g.clipRegionIntersects(bounds)) return;
    const bool comet = style == PlayheadStyle::comet;
    const bool shadow = style == PlayheadStyle::shadowTrail;
    const auto line = playheadInk(colour);
    const auto bright = line.interpolatedWith(isLightScheme() ? juce::Colours::black : juce::Colours::white, 0.72f);
    if (shadow || comet || style == PlayheadStyle::lightTrail)
    {
        const auto ink = shadow ? juce::Colours::black : line;
        juce::ColourGradient trail(ink.withAlpha(0.0f), static_cast<float>(bounds.getX()), 0.0f,
                                   comet ? bright.withAlpha(0.94f * intensity) : ink.withAlpha(0.72f * intensity),
                                   static_cast<float>(x), 0.0f, false);
        if (comet)
        {
            trail.addColour(0.55, line.withAlpha(0.16f * intensity));
            trail.addColour(0.92, line.withAlpha(0.80f * intensity));
        }
        g.setGradientFill(trail);
        g.fillRect(bounds.withRight(x));
    }
    if (style == PlayheadStyle::glow || comet)
    {
        const int radius = bounds.getRight() - x - lineWidth;
        for (int i = radius; i > 0; --i)
        {
            g.setColour(line.withAlpha(intensity * (0.05f + 0.19f * (1.0f - float(i) / radius))));
            g.fillRect(x - i, 0, lineWidth + i * 2, height);
        }
    }
    // Keep the timing line opaque even when its halo and trail are fading.
    g.setColour(style == PlayheadStyle::glow || comet ? line.interpolatedWith(bright, intensity) : line);
    if (style == PlayheadStyle::bold) g.fillRect(bounds);
    else g.fillRect(x, 0, lineWidth, height);
}

void PlayheadPreview::draw(juce::Graphics& g, int width, int height, int x, PlayheadAppearance style)
{
    g.setColour(background);
    g.fillRect(0, 0, width, height);
    g.setColour(grid);
    for (int i = 0; i < width; i += 32) g.fillRect(i, 0, 1, height);
    g.setColour(secondary.withAlpha(0.48f));
    for (int i = 1; i < width; i += 3)
    {
        const auto amplitude = std::abs(std::sin(i * 0.043) * std::cos(i * 0.47));
        const int h = 1 + juce::roundToInt(amplitude * height * 0.40);
        g.fillRect(i, height / 2 - h, 1, h * 2);
    }
    paintPlayhead(g, x, height, style);
}

void PlayheadPreview::paint(juce::Graphics& g)
{
    if (isShowing() && !isTimerRunning()) startTimerHz(30);
    constexpr double travelMs = 3000.0;
    const double elapsed = std::fmod(juce::Time::getMillisecondCounterHiRes(), travelMs + 900.0);
    const auto phase = std::min(1.0, elapsed / travelMs);
    auto frame = appearance;
    if (visiblePlayheadStyle(frame.style, false) != frame.style)
        frame.intensity = elapsed < travelMs ? PlayheadFade::curve(elapsed) : 1.0f - PlayheadFade::curve(elapsed - travelMs);
    draw(g, getWidth(), getHeight(), static_cast<int>((0.12 + 0.84 * phase) * getWidth()), frame);
}

void PlayheadPreview::visibilityChanged()
{
    if (isShowing()) startTimerHz(30);
    else stopTimer();
}

void PlayheadPreview::timerCallback()
{
    if (!isShowing()) stopTimer();
    else repaint();
}
}
