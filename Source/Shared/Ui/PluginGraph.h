#pragma once

#include "SettingsPanel.h"
#include "ReverbLab.h"

namespace studio
{
class PluginGraph final : public juce::Component, private juce::Timer
{
public:
    struct Plot
    {
        juce::Graphics& graphics;
        juce::Rectangle<float> area;

        void drawGrid(juce::Colour colour) const
        {
            graphics.setColour(colour);
            for (int i = 0; i <= 8; ++i)
            {
                const auto x = area.getX() + area.getWidth() * i / 8;
                graphics.drawLine(x, area.getY(), x, area.getBottom(), 0.8f);
            }
            for (int i = 0; i <= 4; ++i)
            {
                const auto y = area.getY() + area.getHeight() * i / 4;
                graphics.drawLine(area.getX(), y, area.getRight(), y, 0.8f);
            }
        }

        void curve(const auto& sample, juce::Colour colour = accent) const
        {
            juce::Path trace;
            for (int i = 0; i <= 192; ++i)
            {
                const auto x = i / 192.0f;
                const auto point = position(x, sample(x));
                if (i == 0) trace.startNewSubPath(point);
                else trace.lineTo(point);
            }
            graphics.setColour(colour);
            graphics.strokePath(trace, juce::PathStrokeType(1.5f));
        }

        void bar(float x, float value, juce::Colour colour = accent, float width = 3) const
        {
            const auto p = position(x, value);
            graphics.setColour(colour);
            graphics.fillRoundedRectangle({p.x - width * 0.5f, p.y, width, area.getBottom() - p.y}, 1);
        }

        void band(float left, float right, juce::Colour colour = accent) const
        {
            graphics.setColour(colour.withAlpha(0.16f));
            const auto first = position(left, 1).x;
            graphics.fillRect(juce::Rectangle<float>{first, area.getY(), position(right, 1).x - first, area.getHeight()});
        }

        void marker(float x, float value, juce::Colour colour = accent) const
        {
            graphics.setColour(colour);
            graphics.fillEllipse(juce::Rectangle<float>(7, 7).withCentre(position(x, value)));
        }

        static float frequency(float x) { return 20 * std::pow(1000.0f, x); }
        static float frequencyPosition(float hz) { return std::log10(std::max(20.0f, hz) / 20) / 3; }

    private:
        juce::Point<float> position(float x, float value) const
        {
            return {area.getX() + area.getWidth() * std::clamp(x, 0.0f, 1.0f),
                    area.getBottom() - area.getHeight() * std::clamp(value, 0.0f, 1.0f)};
        }
    };

    PluginGraph(const char* caption, std::function<void(const Plot&)> render)
        : title(caption), draw(std::move(render))
    {
        setTitle(tr(title));
        setInterceptsMouseClicks(false, false);
        startTimerHz(12);
    }

    void useInstrumentScreen(bool flush = false)
    {
        instrument = true;
        screenInset = flush ? 0.f : .5f;
    }
    void setShowsPresetName(bool visible) { showsPresetName = visible; }
    void setGridVisible(bool visible) { showsGrid = visible; }

    juce::Rectangle<float> paintedFrame(juce::Rectangle<int> bounds) const
    {
        return bounds.toFloat().reduced(screenInset);
    }

    void paint(juce::Graphics& g) override
    {
        const auto frame = paintedFrame(getLocalBounds());
        if (instrument)
            reverbLab::screen(g, frame);
        else
        {
            g.setColour(background);
            g.fillRoundedRectangle(frame, 5);
            g.setColour(grid);
            g.drawRoundedRectangle(frame, 5, 1);
        }
        auto inner = getLocalBounds().reduced(instrument ? 22 : SettingsPanel::padding, instrument ? 16 : 7);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.setColour(instrument ? reverbLab::mint : text);
        auto caption = inner.removeFromTop(18);
        if (showsPresetName)
        {
            caption.removeFromLeft(caption.getWidth() / 2);
            g.drawFittedText(tr(title), caption, juce::Justification::centredRight, 1);
        }
        else g.drawText(tr(title), caption, juce::Justification::centredLeft, false);
        const Plot plot {g, inner.reduced(1, 2).toFloat()};
        if (plot.area.isEmpty()) return;
        if (showsGrid) plot.drawGrid(instrument ? reverbLab::mint.withAlpha(.18f) : grid.withAlpha(.70f));
        draw(plot);
    }

private:
    bool instrument = false, showsPresetName = false, showsGrid = true;
    float screenInset = .5f;
    void timerCallback() override { if (isShowing()) repaint(); }

    const char* title;
    std::function<void(const Plot&)> draw;
};
}
