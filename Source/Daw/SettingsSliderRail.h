#pragma once

#include "../Shared/Ui/SettingsPanel.h"
#include "../Shared/Ui/FaderControls.h"

namespace studio
{
// Track Settings uses channel faders. Keep the same thumb travel and extend
// only the painted track to the left edge of the settings field.
class SettingsFaderLook final : public juce::LookAndFeel_V4
{
public:
    static constexpr int actionColumn = SettingsGrid::rowHeight + SettingsGrid::padding;

    static void enableValueEntry(juce::Slider& slider)
    {
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 72, 23);
        slider.setColour(juce::Slider::textBoxBackgroundColourId, background);
        slider.setColour(juce::Slider::textBoxOutlineColourId, grid.brighter(0.15f));
        slider.setColour(juce::Slider::textBoxTextColourId, text);
    }

    int getSliderThumbRadius(juce::Slider&) override { return faderInset; }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                          float, float, juce::Slider::SliderStyle, juce::Slider& control) override
    {
        const auto centre = y + height * 0.5f;
        const auto opacity = control.isEnabled() ? 1.0f : 0.55f;
        if (background.getBrightness() > 0.6f)
        {
            g.setColour(text.withMultipliedAlpha(0.55f * opacity));
            g.fillRoundedRectangle(0.5f, centre - 1.5f, x + width - 0.5f, 3.0f, 1.5f);
        }
        else
            paintFaderRail(g, {0.5f, centre - horizontalFaderRailHeight * 0.5f,
                               x + width - 0.5f, horizontalFaderRailHeight}, opacity);
        FaderLook::drawFaderCap(g, {position - 6.5f, centre - 6.0f, 13.0f, 12.0f}, true, control, opacity);
    }
};

// Keep the rail flush with the field column while JUCE retains the original
// thumb travel, editable value box and input geometry.
inline void alignSettingsSliderRail(juce::Slider& slider)
{
    class RailLook final : public juce::LookAndFeel_V4
    {
    public:
        void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                              float minimum, float maximum, juce::Slider::SliderStyle style,
                              juce::Slider& control) override
        {
            if (style == juce::Slider::LinearHorizontal && control.getTextBoxPosition() != juce::Slider::TextBoxLeft)
            {
                const auto capRadius = juce::roundToInt(std::min(6.0f, height * 0.25f) * 0.5f);
                const auto left = std::min(x, capRadius);
                width += x - left;
                x = left;
            }
            juce::LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, position, minimum, maximum, style, control);
        }
    };
    static RailLook look;
    slider.setLookAndFeel(&look);
}
}
