#pragma once

#include "ControlStyle.h"

namespace studio
{
inline void paintPedalSlideThumb(juce::Graphics& g, juce::Rectangle<float> thumb, bool vertical, bool muted = false)
{
    const auto top = juce::Colour(muted ? 0xffffb9bc : 0xffdcd6cf);
    const auto bottom = juce::Colour(muted ? 0xffa14249 : 0xff746f77);
    g.setGradientFill(juce::ColourGradient::vertical(top, bottom, thumb));
    g.fillRoundedRectangle(thumb, 2);
    g.setColour(juce::Colour(0xff343039));
    g.drawRoundedRectangle(thumb, 2, 1);
    for (int mark = -1; mark <= 1; ++mark)
    {
        if (vertical)
            g.drawHorizontalLine(juce::roundToInt(thumb.getCentreY()) + 3 * mark, thumb.getX() + 2, thumb.getRight() - 2);
        else
            g.drawVerticalLine(juce::roundToInt(thumb.getCentreX()) + 3 * mark, thumb.getY() + 3, thumb.getBottom() - 3);
    }
}

struct PedalSliderSwitchLook final : juce::LookAndFeel_V4
{
    static constexpr int thumbWidth = 11;
    static constexpr int captionTop = 13;
    static constexpr float grooveTop = 3.f, grooveHeight = 7.f;
    juce::StringArray names;
    juce::String heading, readoutLabel;
    bool mute = false, showValue = false, useWideStops = false;
    float captionSize = 8.5f, topInset = 0.f;
    juce::Colour captionInk {0xffeee7ec}, selectedInk {0xffffd6a6};

    int headingHeight() const { return heading.isEmpty() ? 0 : 10; }
    bool usesReadout() const { return mute || showValue || (!useWideStops && names.size() > 4) || readoutLabel.isNotEmpty(); }

    juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override
    {
        const auto stops = names.size();
        const auto preferredTravel = useWideStops ? slider.getWidth() * (stops - 1) / std::max(1, stops)
                                                   : thumbWidth * (stops - 1);
        const auto travel = std::min(preferredTravel, std::max(1, slider.getWidth() - thumbWidth - 4));
        return {slider.getLocalBounds().withSizeKeepingCentre(travel, slider.getHeight()), {}};
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                          float, float, juce::Slider::SliderStyle, juce::Slider& slider) override
    {
        constexpr float endInset = thumbWidth * 0.5f + 2.0f;
        const auto captionY = y + headingHeight() + captionTop + juce::roundToInt(topInset);
        const auto captionHeight = height - (captionY - y);
        const juce::Rectangle<float> groove(x - endInset, y + headingHeight() + grooveTop + topInset,
                                            width + 2 * endInset, grooveHeight);
        const auto selected = juce::roundToInt(slider.getValue());
        const auto muted = mute && selected == 0;
        g.setColour(juce::Colour(0xff211d26));
        g.fillRoundedRectangle(groove, 3);
        const auto outline = juce::Colour(muted ? 0xffd36f74 : 0xff8c8493);
        g.setColour(slider.hasKeyboardFocus(true) ? accent : outline);
        g.drawRoundedRectangle(groove, 3, 1);
        g.setFont(juce::FontOptions(captionSize, juce::Font::bold));
        if (heading.isNotEmpty())
        {
            g.setColour(captionInk);
            g.drawFittedText(heading, {0, y, slider.getWidth(), headingHeight()}, juce::Justification::centred, 1);
        }
        if (usesReadout())
        {
            g.setColour(muted ? juce::Colour(0xffffb1b4) : selectedInk);
            const auto value = slider.getTextFromValue(selected);
            const auto caption = readoutLabel.isEmpty() ? value : readoutLabel + "  " + value;
            g.drawFittedText(caption, {0, captionY, slider.getWidth(), captionHeight}, juce::Justification::centredTop, 1);
        }
        for (int i = 0; i < names.size(); ++i)
        {
            const auto centre = slider.getPositionOfValue(i);
            if (!usesReadout())
            {
                const auto labelX = (i * slider.getWidth() + names.size() - 1) / names.size();
                const auto labelEnd = ((i + 1) * slider.getWidth() + names.size() - 1) / names.size();
                g.setColour(i == selected ? (muted ? juce::Colour(0xffffb1b4) : selectedInk) : captionInk);
                g.drawFittedText(names[i], {labelX, captionY, labelEnd - labelX, captionHeight},
                                 juce::Justification::centredTop, 1, 0.62f);
            }
            g.setColour(juce::Colour(0xff99929e));
            g.fillEllipse(centre - 1, groove.getCentreY() - 1, 2, 2);
        }
        const auto thumb = juce::Rectangle<float>(thumbWidth, 11.0f)
            .withCentre({position, groove.getCentreY()});
        paintPedalSlideThumb(g, thumb, false, muted);
    }
};
}
