#include "EqualizerView.h"

namespace studio
{
void EqualizerView::EqFaderLook::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                                                 float position, float, float, juce::Slider::SliderStyle,
                                                 juce::Slider& slider)
{
    const auto centre = x + width * 0.5f;
    const auto opacity = slider.isEnabled() ? 1.0f : 0.55f;
    const auto zero = juce::roundToInt(slider.getPositionOfValue(0));
    g.setColour(secondary.withAlpha(0.45f * opacity));
    g.drawHorizontalLine(zero, centre - 7, centre + 7);

    // Use the compact track rail vertically. Align the bevel with physical pixels.
    constexpr auto slotWidth = horizontalFaderRailHeight - 1.0f; // Includes a 1 px centered outline.
    const juce::Rectangle<float> rail {std::floor(centre) + 0.5f - slotWidth * 0.5f,
        y - railExtension + 0.5f, slotWidth, height + 2.0f * railExtension - 1.0f};
    paintFaderRail(g, rail, opacity);
    if (!isLightScheme())
    {
        // Maintain a visible bevel against the dark selected channel fill.
        g.setColour(secondary);
        g.drawRoundedRectangle(rail, 2.5f, 1.0f);
    }

    const auto capWidth = juce::jlimit(8.0f, 17.0f, width - 4.0f);
    FaderLook::drawFaderCap(g, {centre - capWidth / 2, position - 5, capWidth, 10.0f}, false, slider, opacity);
}
}
