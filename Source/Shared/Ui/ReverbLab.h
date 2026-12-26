#pragma once

#include "BinaryData.h"
#include "ControlStyle.h"
#include "RotaryValueArc.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace studio::reverbLab
{
inline constexpr int faceplateInset = 4;
inline constexpr int screenGlassInset = 7;
inline constexpr int selectorSize = pluginActionSize;
inline constexpr int selectorCaptionHeight = 16;
inline int selectorRowWidth(int count)
{
    return count * selectorSize + std::max(0, count - 1) * SettingsGrid::padding;
}

inline const juce::Colour ink {0xff29271f}, mint {0xffa3e0bb}, amber {0xffe4a054}, glass {0xff0c1b18};
inline juce::Image material()
{
    // ReverbLabEnamel.png is the 76 × 76 crop at (168, 349) in the original faceplate artwork.
    const auto artwork = juce::ImageFileFormat::loadFrom(BinaryData::ReverbLabEnamel_png, BinaryData::ReverbLabEnamel_pngSize);
    // The cached tile can outlive every editor. Its destructor must be safe during VST3 DLL unload.
    juce::Image sample(juce::Image::ARGB, 76, 76, true, juce::SoftwareImageType{});
    juce::Graphics(sample).drawImageAt(artwork, 0, 0);
    return sample;
}

inline void chassis(juce::Graphics& g, juce::Rectangle<float> face)
{
    g.fillAll(juce::Colour(0xff827e73));
    g.setColour(juce::Colour(0xffe7e2d4));
    g.drawRoundedRectangle(face.reduced(1.5f), 8, 2);
    static const auto enamel = material();
    g.setColour(juce::Colour(0xffdcd5c4));
    g.fillRoundedRectangle(face.reduced(faceplateInset), 6);
    g.setTiledImageFill(enamel, 0, 0, .38f);
    g.fillRoundedRectangle(face.reduced(faceplateInset), 6);
}

inline void screen(juce::Graphics& g, juce::Rectangle<float> frame)
{
    const auto rim = frame.reduced(1);
    g.setColour(ink);
    g.fillRoundedRectangle(frame, 11);
    juce::ColourGradient metal(juce::Colour(0xfff1ecdd), rim.getTopLeft(), juce::Colour(0xffb3ad9e), rim.getBottomRight(), false);
    metal.addColour(0.32, juce::Colour(0xff979386));
    metal.addColour(0.7, juce::Colour(0xffe7e2d4));
    g.setGradientFill(metal);
    g.fillRoundedRectangle(rim, 10);
    g.setColour(juce::Colour(0xff45443c));
    g.fillRoundedRectangle(rim.reduced(4), 7);
    const auto display = frame.reduced(screenGlassInset);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1b3027), display.getCentre(), glass.darker(.6f), display.getTopLeft(), true));
    g.fillRoundedRectangle(display, 6);
    g.setColour(mint.withAlpha(.034f));
    for (auto y = display.getY()+5; y < display.getBottom()-3; y += 3)
        g.drawHorizontalLine(juce::roundToInt(y), display.getX()+3, display.getRight()-3);
}

class HardwareLook final : public juce::LookAndFeel_V4
{
    static constexpr float arcRadiusScale = .47f;
    static constexpr float arcStrokeWidth = 1.7f;

public:
    static float indicatorTop(juce::Rectangle<int> sliderBounds)
    {
        const auto bounds = sliderBounds.toFloat();
        return bounds.getCentreY() - arcRadiusScale * std::min(bounds.getWidth(), bounds.getHeight())
                                  - arcStrokeWidth * .5f;
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float value,
                          float start, float end, juce::Slider& slider) override
    {
        const auto c = juce::Rectangle<float>((float)x, (float)y, (float)w, (float)h).getCentre();
        const float r = arcRadiusScale * std::min(w,h);
        const auto angle = start + value * (end - start);
        paintRotaryValueArc(g, c, r, start, end, value, slider.isEnabled() ? 1.f : .48f,
                            juce::Colour(0xff777366), arcStrokeWidth);
        const float gripRadius = .89f * r;
        const float faceRadius = .83f * gripRadius;
        const auto circle = [c](float radius) {
            return juce::Rectangle<float>(radius * 2, radius * 2).withCentre(c);
        };
        g.setColour(juce::Colour(0xff22231f));
        g.fillEllipse(circle(gripRadius));
        constexpr int ribs = 52;
        g.setColour(juce::Colour(0xff56564f));
        for (int i = 0; i < ribs; ++i)
        {
            const float ribAngle = juce::MathConstants<float>::twoPi * i / ribs;
            g.drawLine({c.getPointOnCircumference(faceRadius, ribAngle),
                        c.getPointOnCircumference(gripRadius - 1.f, ribAngle)}, 1.f);
        }
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3a3b36), c, juce::Colour(0xff282925),
                                               c.translated(faceRadius, 0.f), true));
        g.fillEllipse(circle(faceRadius));
        g.setColour(juce::Colour(0xff171815));
        g.drawEllipse(circle(faceRadius), 1.f);
        g.setColour(juce::Colour(0xffe5decb));
        g.drawLine({c.getPointOnCircumference(.26f * faceRadius, angle),
                    c.getPointOnCircumference(.91f * faceRadius, angle)}, 2.3f);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced(.8f);
        g.setColour(ink);
        g.fillRoundedRectangle(r, 4);
        auto top = juce::Colour(0xffeae5d6), bottom = juce::Colour(0xffb2ad9e);
        if (down) std::swap(top,bottom);
        g.setGradientFill(juce::ColourGradient(over ? top.brighter(.18f) : top, r.getTopLeft(), bottom, r.getBottomLeft(), false));
        g.fillRoundedRectangle(r.reduced(1), 3);
        if (b.hasKeyboardFocus(false)) { g.setColour(ink); g.drawRoundedRectangle(r.reduced(3), 2, 1); }
    }
};

inline void switchFace(juce::Graphics& g, juce::Button& b, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced(.6f);
    const auto leftJoined = b.isConnectedOnLeft();
    const auto rightJoined = b.isConnectedOnRight();
    if (leftJoined) r = r.withLeft(0.f);
    if (rightJoined) r = r.withRight(static_cast<float>(b.getWidth()));

    const auto face = [leftJoined, rightJoined](juce::Rectangle<float> bounds, float radius) {
        juce::Path shape;
        shape.addRoundedRectangle(bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(), radius, radius,
                                  !leftJoined, !rightJoined, !leftJoined, !rightJoined);
        return shape;
    };
    const auto enabled = b.isEnabled();
    const auto selected = b.getToggleState();
    const auto top = down && enabled ? juce::Colour(0xff777063)
                   : over && enabled ? juce::Colour(0xff606056) : juce::Colour(0xff494a42);
    const auto bottom = down && enabled ? juce::Colour(0xff34352d) : juce::Colour(0xff232720);
    const auto insetFace = face(r.reduced(1), 3);
    g.setColour(ink);
    g.fillPath(face(r, 4));
    g.setGradientFill(juce::ColourGradient(top, r.getTopLeft(), bottom, r.getBottomLeft(), false));
    g.fillPath(insetFace);
    if (selected)
    {
        g.setColour(enabled ? amber : amber.interpolatedWith(ink, .55f));
        g.strokePath(insetFace, juce::PathStrokeType(1.4f));
    }
    if (enabled && b.hasKeyboardFocus(false))
    {
        g.setColour(mint);
        g.strokePath(face(r.reduced(3), 2.5f), juce::PathStrokeType(1.f));
    }
}
}
