#pragma once

#include "ControlStyle.h"
#include "RotaryValueArc.h"

namespace studio
{
inline constexpr float horizontalFaderRailHeight = 5.0f;

inline void paintFaderRail(juce::Graphics& g, juce::Rectangle<float> rail, float opacity)
{
    g.setColour(juce::Colour(0xff0c1219));
    g.fillRoundedRectangle(rail, 2.5f);
    g.setColour(juce::Colour(0xff535f69).withAlpha(0.62f * opacity));
    g.drawRoundedRectangle(rail, 2.5f, 1.0f);
}

inline constexpr int faderInset = 7;

inline void styleValueHint(juce::BubbleComponent& hint)
{
    hint.setColour(juce::BubbleComponent::backgroundColourId, panel.brighter(0.2f).withAlpha(1.0f));
    hint.setColour(juce::BubbleComponent::outlineColourId, grid.brighter(0.35f).withAlpha(1.0f));
}

class ValueHintSlider final : public juce::Slider
{
public:
    ValueHintSlider()
    {
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
        setColour(juce::TooltipWindow::textColourId, text);
    }

    void reservePopupClicks() { popupReserved = true; }

private:
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (!popupGesture) juce::Slider::mouseDrag(event);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (!std::exchange(popupGesture, false)) juce::Slider::mouseUp(event);
    }

    bool popupReserved = false, popupGesture = false;

    void paintOverChildren(juce::Graphics& graphics) override
    {
        if (hasKeyboardFocus(false))
        {
            graphics.setColour(accent);
            graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1), 3, 1.5f);
        }
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        popupGesture = popupReserved && event.mods.isPopupMenu();
        if (popupGesture) return;
        juce::Slider::mouseDown(event);
        positionHint();
    }

    void mouseMove(const juce::MouseEvent& event) override
    {
        juce::Slider::mouseMove(event);
        positionHint();
    }

    void mouseEnter(const juce::MouseEvent& event) override
    {
        juce::Slider::mouseEnter(event);
        positionHint();
    }

    void valueChanged() override { positionHint(); }

    void positionHint()
    {
        auto* bubble = dynamic_cast<juce::BubbleComponent*>(getCurrentPopupDisplay());
        if (!bubble)
            return;
        styleValueHint(*bubble);
        if (!(isHorizontal() || isVertical()))
            return;
        const auto thumb = juce::roundToInt(getPositionOfValue(getValue()));
        const auto bounds = getLocalBounds();
        auto target = isHorizontal() ? bounds.withX(thumb - 2).withWidth(4)
                                     : bounds.withY(thumb - 2).withHeight(4);
        bubble->setAllowedPlacement(isHorizontal() ? juce::BubbleComponent::above | juce::BubbleComponent::below
                                                    : juce::BubbleComponent::left | juce::BubbleComponent::right);
        if (auto* parent = bubble->getParentComponent())
            target = parent->getLocalArea(this, target);
        else
            target = localAreaToGlobal(target).transformedBy(bubble->getTransform().inverted());
        bubble->setPosition(target);
    }
};

class FaderLook final : public juce::LookAndFeel_V4
{
    static constexpr int verticalThumbInset = 11, verticalRailExtension = 2;

public:
    static constexpr float verticalRailRatio = 0.66f;
    // The rail's centered outline also paints into the pixel just outside its fill.
    static constexpr int verticalRailPixelInset = verticalThumbInset - verticalRailExtension - 1;

    explicit FaderLook(bool drawRail = true) : drawHorizontalRail(drawRail) {}
    enum class RotaryScale { ticks, valueArc, compactArc, channel };
    explicit FaderLook(RotaryScale scale, juce::Colour arcColour = rotaryArcValueColour)
        : drawHorizontalRail(true), rotaryScale(scale), valueArcColour(arcColour) {}
    bool usesCompactArc() const { return rotaryScale == RotaryScale::compactArc; }
    // Painted extents of a compact knob with the normal, downward-opening sweep.
    static juce::Rectangle<float> compactDialBounds(float dialSize, juce::Slider::RotaryParameters sweep)
    {
        const float centre = dialSize * 0.5f;
        const float radius = (dialSize - 1.0f) * 0.5f;
        const float gripRadius = compactGripScale * compactGripBaseRadius(radius);
        const float arcRadius = (radius + gripRadius) * 0.5f;
        const float extent = arcRadius + rotaryArcStroke * 0.5f;
        const float arcBottom = -std::min(std::cos(sweep.startAngleRadians), std::cos(sweep.endAngleRadians)) * arcRadius;
        const float bottom = std::max(arcBottom + rotaryArcStroke * 0.5f, gripRadius + gripShadowOffset + gripShadowSpread);
        return {centre - extent, centre - extent, 2 * extent, extent + bottom};
    }
    void centreArcOnZero(juce::Slider& slider) { centredArc = &slider; }
    void setVerticalMeter(bool enabled) { verticalMeter = enabled; }

private:
    const juce::Slider* centredArc = nullptr;
    static constexpr float compactGripScale = 0.8f;
    static constexpr float gripShadowOffset = 0.9f, gripShadowSpread = 0.5f;
    static float compactGripBaseRadius(float radius) { return radius - std::min(8.0f, radius * 0.29f); }

    int getSliderThumbRadius(juce::Slider& slider) override
    {
        if (slider.isVertical()) return verticalThumbInset;
        return slider.isHorizontal() ? faderInset : juce::LookAndFeel_V4::getSliderThumbRadius(slider);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                          float, float, juce::Slider::SliderStyle, juce::Slider& slider) override
    {
        if (slider.isVertical())
            drawVerticalFader(g, x, y, width, height, position, slider);
        else
            drawCompactFader(g, x, y, width, height, position, slider);
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float position, float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto diameter = static_cast<float>(std::min(width, height));
        const auto outer = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                             static_cast<float>(width), static_cast<float>(height))
                               .withSizeKeepingCentre(diameter, diameter).reduced(0.5f);
        const auto opacity = slider.isEnabled() ? 1.0f : 0.48f;
        const auto centre = outer.getCentre();
        const auto radius = outer.getWidth() * 0.5f;
        const auto direction = [](float angle) { return juce::Point<float>(std::sin(angle), -std::cos(angle)); };
        const auto fullGripRadius = usesCompactArc() ? compactGripBaseRadius(radius) : radius * 0.71f;
        const auto gripRadius = usesCompactArc() ? fullGripRadius * compactGripScale : fullGripRadius;
        const auto grip = outer.withSizeKeepingCentre(2.0f * gripRadius, 2.0f * gripRadius);
        const auto angle = startAngle + position * (endAngle - startAngle);
        if (rotaryScale == RotaryScale::channel)
        {
            // The border occupies the outermost pixel of the control. Centre
            // the scale in the remaining space, keeping the original grip.
            const auto ring = outer.expanded(0.5f);
            const auto well = ring.reduced(1.0f);
            g.setColour(juce::Colour(0xff586571));
            g.fillEllipse(ring);
            g.setColour(juce::Colour(0xff13181e));
            g.fillEllipse(well);
            const auto arcRadius = (gripRadius + well.getWidth() * 0.5f) * 0.5f;
            paintRotaryValueArc(g, centre, arcRadius, startAngle, endAngle, position, opacity,
                                rotaryArcTrackColour, rotaryArcStroke, false, valueArcColour,
                                centredArc == &slider ? static_cast<float>(slider.valueToProportionOfLength(0.0)) : 0.0f);
        }
        else if (rotaryScale != RotaryScale::ticks)
        {
            const auto arcRadius = (gripRadius + radius) * 0.5f;
            paintRotaryValueArc(g, centre, arcRadius, startAngle, endAngle, position, opacity,
                                rotaryArcTrackColour, rotaryArcStroke, true, valueArcColour);
        }
        else
        {
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff505b64), outer.getX(), outer.getY(),
                juce::Colour(0xff20262d), outer.getRight(), outer.getBottom(), false));
            g.fillEllipse(outer);
            g.setColour(juce::Colour(0xff13181e));
            constexpr float borderWidth = 1.1f;
            g.fillEllipse(outer.reduced(borderWidth));

            constexpr int tickSteps = 8;
            for (int i = 0; i <= tickSteps; ++i)
            {
                const auto fraction = static_cast<float>(i) / tickSteps;
                const auto offset = direction(startAngle + fraction * (endAngle - startAngle));
                const bool middle = i == tickSteps / 2;
                g.setColour(secondary.withAlpha((middle ? 0.68f : 0.32f) * opacity));
                g.drawLine(juce::Line<float>(centre + offset * (radius - (middle ? 4.2f : 3.5f)),
                                             centre + offset * (radius - 1.7f)), middle ? 1.2f : 0.8f);
            }
        }

        g.setColour(juce::Colours::black.withAlpha(0.54f));
        g.fillEllipse(grip.translated(0.4f, gripShadowOffset).expanded(gripShadowSpread));
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff505a63), grip.getX(), grip.getY(),
            juce::Colour(0xff252b32), grip.getRight(), grip.getBottom(), false));
        g.fillEllipse(grip);
        const int ribs = (rotaryScale == RotaryScale::ticks || rotaryScale == RotaryScale::channel) ? 16 : 0;
        for (int i = 0; i < ribs; ++i)
        {
            const auto ribAngle = angle + i * juce::MathConstants<float>::twoPi / ribs;
            const auto rib = direction(ribAngle);
            const auto light = 0.22f + 0.13f * (-rib.x - rib.y) / 1.42f;
            g.setColour(juce::Colour(0xffaab3b6).withAlpha(light * opacity));
            g.drawLine(juce::Line<float>(centre + rib * (gripRadius - 2.4f),
                                         centre + rib * (gripRadius - 0.45f)), 0.75f);
        }

        const auto face = grip.reduced(2.7f);
        const auto highlights = slider.isMouseOverOrDragging() ? juce::Colour(0xff656f77) : juce::Colour(0xff535e66);
        g.setGradientFill(juce::ColourGradient(highlights, face.getCentreX() - 2, face.getY(),
            juce::Colour(0xff323b43), face.getCentreX() + 3, face.getBottom(), false));
        g.fillEllipse(face);
        g.setColour(juce::Colour(0xffa4adb0).withAlpha(0.34f * opacity));
        g.drawEllipse(face, 0.65f);

        const auto offset = direction(angle);
        const auto tip = gripRadius - 1.2f;
        const auto base = usesCompactArc() ? tip - std::min(12.0f, fullGripRadius * 0.44f) : 4.3f;
        const juce::Line<float> notch(centre + offset * base, centre + offset * tip);
        g.setColour(juce::Colours::black.withAlpha(0.74f));
        g.drawLine(notch, 3.0f);
        g.setColour(juce::Colour(0xffddd6c1).withAlpha(opacity));
        g.drawLine(notch, 1.35f);
    }

    static constexpr std::array gainTicks {6, 0, -6, -12, -18, -24, -30, -36};

    static bool majorGainTick(int level) { return level == 6 || level % 12 == 0; }

public:
    static void drawFaderCap(juce::Graphics& g, juce::Rectangle<float> cap, bool horizontal,
                             const juce::Component& control, float opacity)
    {
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillRoundedRectangle(cap.translated(0.0f, horizontal ? 1.0f : 1.5f), 3.0f);
        const auto brushed = control.isMouseOverOrDragging() ? juce::Colour(0xffc9d1d6) : juce::Colour(0xffa1adb5);
        g.setGradientFill(juce::ColourGradient(brushed.withMultipliedAlpha(opacity), cap.getX(), cap.getY(),
            juce::Colour(0xff3e4953).withMultipliedAlpha(opacity), cap.getX(), cap.getBottom(), false));
        g.fillRoundedRectangle(cap, 3.0f);
        g.setColour(juce::Colour(0xff151d25).withAlpha(0.85f));
        g.drawRoundedRectangle(cap, 3.0f, 0.9f);
        if (horizontal)
        {
            const auto mark = juce::roundToInt(cap.getCentreX());
            g.drawVerticalLine(mark - 1, cap.getY() + 2, cap.getBottom() - 2);
            g.setColour(juce::Colour(0xffe1eaeb).withAlpha(opacity));
            g.drawVerticalLine(mark, cap.getY() + 3, cap.getBottom() - 3);
        }
        else
        {
            const auto mark = juce::roundToInt(cap.getCentreY());
            g.drawHorizontalLine(mark - 1, cap.getX() + 3, cap.getRight() - 3);
            g.setColour(juce::Colour(0xffe1eaeb).withAlpha(opacity));
            g.drawHorizontalLine(mark, cap.getX() + 4, cap.getRight() - 4);
        }
    }

private:
    void drawCompactFader(juce::Graphics& g, int x, int y, int width, int height,
                          float position, juce::Slider& slider) const
    {
        const auto centre = y + height * 0.5f;
        const auto opacity = slider.isEnabled() ? 1.0f : 0.55f;
        if (drawHorizontalRail)
            paintFaderRail(g, {static_cast<float>(x), centre - horizontalFaderRailHeight * 0.5f,
                               static_cast<float>(width), horizontalFaderRailHeight}, opacity);
        drawFaderCap(g, {position - 6.5f, centre - 6.0f, 13.0f, 12.0f}, true, slider, opacity);
    }

    void drawVerticalFader(juce::Graphics& g, int x, int y, int width, int height,
                           float position, juce::Slider& slider) const
    {
        const auto centre = x + width * (verticalMeter ? 0.5f : verticalRailRatio);
        const auto opacity = slider.isEnabled() ? 1.0f : 0.55f;
        if (!verticalMeter)
        {
            paintFaderRail(g, {centre - 3.5f, static_cast<float>(y - verticalRailExtension),
                              7.0f, static_cast<float>(height + 2 * verticalRailExtension)}, opacity);

            g.setFont(juce::FontOptions(9.0f));
            for (const auto level : gainTicks)
            {
                const auto tick = slider.getPositionOfValue(level);
                const auto major = majorGainTick(level);
                g.setColour((level == 0 ? text : secondary).withAlpha((major ? 0.88f : 0.42f) * opacity));
                g.drawHorizontalLine(juce::roundToInt(tick), centre + 5.0f, centre + (major ? 11.0f : 8.0f));
                if (major)
                    g.drawText(level > 0 ? "+6" : juce::String(level), x, juce::roundToInt(tick) - 6,
                               std::max(0, juce::roundToInt(centre) - x - 13), 12, juce::Justification::centredRight);
            }
        }

        drawFaderCap(g, {centre - 12.0f, position - 9.0f, 24.0f, 18.0f}, false, slider, opacity);
    }

    const bool drawHorizontalRail;
    bool verticalMeter = false;
    RotaryScale rotaryScale = RotaryScale::ticks;
    juce::Colour valueArcColour = rotaryArcValueColour;
};
}
