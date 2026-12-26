#pragma once

#include "BoardControls.h"
#include "../../Shared/Ui/InstrumentPanel.h"
#include "../../Shared/Ui/PedalFootswitch.h"

namespace studio::smoozy
{
inline void power(juce::Graphics& g, int)
{
    juce::Path arc;
    arc.addCentredArc(0.f, 0.f, 5.1f, 5.1f, 0.f, .64f, 5.65f, true);
    g.strokePath(arc, juce::PathStrokeType(1.25f));
    g.drawLine(0.f, -6.1f, 0.f, -.4f, 1.25f);
}

struct Footswitch final : instrumentPanel::SwitchButton
{
    Footswitch() { icon = power; }

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        const auto bounds = getLocalBounds().toFloat();
        const auto centre = bounds.getCentre();
        drawPedalFootswitch(g, bounds, over, down, hasKeyboardFocus(false));
        if (getToggleState())
        {
            g.setColour(juce::Colour(0xffb9ead5));
            g.drawEllipse(juce::Rectangle<float>(29.f, 29.f).withCentre(centre), 1.4f);
        }
        g.setColour(juce::Colour(down ? 0xfff8ece1 : 0xff17221c));
        g.addTransform(juce::AffineTransform::translation(centre.x, centre.y));
        power(g, 0);
    }
};

inline void screw(juce::Graphics& g, juce::Point<float> p, bool turned)
{
    const auto well = juce::Rectangle<float>(8.f, 8.f).withCentre(p);
    g.setColour(juce::Colour(0x88362f26));
    g.fillEllipse(well.expanded(.8f).translated(0, .5f));
    g.setGradientFill({juce::Colour(0xffebe4d4), well.getTopLeft(),
                       juce::Colour(0xff68635d), well.getBottomRight(), false});
    g.fillEllipse(well);
    const auto tilt = turned ? -1.3f : 1.3f;
    g.setColour(juce::Colour(0xff444343));
    g.drawLine(p.x - 2.5f, p.y - tilt, p.x + 2.5f, p.y + tilt, .95f);
}

inline void artMark(juce::Graphics& g, juce::Rectangle<float> area, std::size_t style, juce::Colour ink)
{
    auto x = area.getX();
    auto y = area.getY();
    const auto w = area.getWidth();
    const auto h = area.getHeight();
    g.setColour(ink);
    if (style == 0)
    {
        for (int stripe = 0; stripe < 6; ++stripe)
        {
            const auto gap = static_cast<float>(stripe) * w / 12.f;
            g.drawLine(x + gap, y, x + w - gap, y + h, .75f);
            g.drawLine(x + w - gap, y, x + gap, y + h, .75f);
        }
    }
    else if (style == 1)
    {
        for (int line = 0; line < 4; ++line)
        {
            const auto step = static_cast<float>(line) * 5.f;
            juce::Path slope;
            slope.startNewSubPath(x, y + step);
            slope.lineTo(x + w * .29f, y + step);
            slope.lineTo(x + w * .70f, y + h - 15.f + step);
            slope.lineTo(x + w, y + h - 15.f + step);
            g.strokePath(slope, juce::PathStrokeType(1.25f));
        }
    }
    else if (style == 2)
    {
        const auto centre = area.getCentre();
        for (int ray = 0; ray < 24; ++ray)
        {
            const auto angle = juce::MathConstants<float>::twoPi * static_cast<float>(ray) / 24.f;
            g.drawLine({centre.getPointOnCircumference(6.5f, angle),
                        centre.getPointOnCircumference(ray % 2 == 0 ? 10.f : 8.f, angle)}, 1.f);
        }
        g.drawEllipse(juce::Rectangle<float>(11.f, 11.f).withCentre(centre), 1.f);
    }
    else if (style == 3)
    {
        for (int row = 0; row < 3; ++row)
        {
            const auto width = w * (.42f + .29f * row);
            const auto cx = area.getCentreX(), cy = y + static_cast<float>(row) * h * .25f;
            juce::Path fan;
            fan.startNewSubPath(cx - width * .5f, cy + h * .5f);
            fan.lineTo(cx, cy);
            fan.lineTo(cx + width * .5f, cy + h * .5f);
            g.strokePath(fan, juce::PathStrokeType(1.3f));
        }
    }
    else
    {
        for (int row = 0; row < 4; ++row)
        {
            const auto baseline = y + (static_cast<float>(row) + .5f) * h / 4.f;
            juce::Path wave;
            wave.startNewSubPath(x, baseline);
            const auto height = style == 4 ? 4.f : 7.f;
            wave.cubicTo(x + w * .29f, baseline - height, x + w * .41f, baseline + height,
                         x + w * .57f, baseline);
            wave.cubicTo(x + w * .73f, baseline - height, x + w * .87f, baseline + height,
                         x + w, baseline);
            g.strokePath(wave, juce::PathStrokeType(style == 4 ? 1.f : 1.35f));
        }
    }
}

// Follow the direction of the cable with alternating strands of the braid.
inline void braidedCord(juce::Graphics& g, const juce::Path& line)
{
    using Stroke = juce::PathStrokeType;
    g.setColour(juce::Colour(0x550b100f));
    g.strokePath(line, Stroke(10.f, Stroke::curved, Stroke::rounded), juce::AffineTransform::translation(0.f, 2.f));
    g.setColour(juce::Colour(0xff141819));
    g.strokePath(line, Stroke(9.f, Stroke::curved, Stroke::rounded));
    g.setColour(juce::Colour(0xff414744));
    g.strokePath(line, Stroke(6.5f, Stroke::curved, Stroke::rounded));
    const float length = line.getLength();
    for (float s = 2.f; s + 2.f < length; s += 4.f)
    {
        const auto a = line.getPointAlongPath(s - 2.f), b = line.getPointAlongPath(s + 2.f);
        const juce::Point<float> normal((a.y - b.y) * .77f, (b.x - a.x) * .77f);
        g.setColour(juce::Colour(0xffcfb684));
        g.drawLine({a + normal, b}, 1.5f);
        g.setColour(juce::Colour(0xff978568));
        g.drawLine({b, a - normal}, 1.5f);
    }
}

class PedalKnobLook final : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float position,
                          float start, float end, juce::Slider&) override
    {
        juce::Graphics::ScopedSaveState state(g);
        const auto c = juce::Rectangle<int>(x, y, w, h).toFloat().getCentre();
        const auto angle = start + (end - start) * position;
        g.addTransform(juce::AffineTransform::scale(std::min(w, h) / 46.f).translated(c.x, c.y));

        // Round skirt and two concave shoulders under the raised black grip.
        const juce::Rectangle<float> skirt(-20.5f, -19.5f, 41.f, 41.f);
        g.setColour(juce::Colour(0x65121516));
        g.fillEllipse(skirt.translated(.7f, 1.5f));
        juce::ColourGradient rim(juce::Colour(0xff111215), -21.f, 0.f, juce::Colour(0xff08090b), 21.f, 0.f, false);
        rim.addColour(.15, juce::Colour(0xff737579));
        rim.addColour(.35, juce::Colour(0xff24262a));
        rim.addColour(.78, juce::Colour(0xff414347));
        g.setGradientFill(rim);
        g.fillEllipse(skirt);
        g.setGradientFill({juce::Colour(0xff08090b), -4.f, -5.f, juce::Colour(0xff393b41), 11.f, 10.f, true});
        g.fillEllipse(skirt.reduced(.6f).translated(0.f, -1.5f));
        const auto turn = juce::AffineTransform::rotation(angle);
        for (float side : {-1.f, 1.f})
        {
            juce::Path recess;
            recess.startNewSubPath(5.f * side, -16.f);
            recess.cubicTo(20.f * side, -12.f, 25.f * side, 8.f, 5.f * side, 16.f);
            recess.closeSubPath();
            const auto light = side * std::cos(angle) < 0.f ? 0xff63666a : 0xff292c31;
            const auto from = juce::Point<float>(5.f * side, 0.f).transformedBy(turn);
            const auto to = juce::Point<float>(19.f * side, 0.f).transformedBy(turn);
            juce::ColourGradient curve(juce::Colour(0xff030407), from, juce::Colour(0xff07080a), to, false);
            curve.addColour(.68, juce::Colour(light));
            g.setGradientFill(curve);
            g.fillPath(recess, turn);
        }

        // Lift the cap towards the viewer, keeping the highlight fixed to the light source.
        juce::Path cap;
        cap.addRoundedRectangle(-7.2f, -19.5f, 14.4f, 39.f, 3.f);
        g.setColour(juce::Colour(0xff06070a));
        g.fillPath(cap, turn.translated(0.f, .7f));
        g.setGradientFill(rim);
        g.fillPath(cap, turn.translated(0.f, -.6f));
        const auto top = turn.translated(0.f, -2.5f);
        g.setGradientFill({juce::Colour(0xff373c42), -11.f, -17.f, juce::Colour(0xff0a0c10), 9.f, 11.f, false});
        g.fillPath(cap, top);
        g.setGradientFill({juce::Colour(0xffb5b9ba), -9.f, -14.f, juce::Colour(0xff212428), 7.f, 11.f, false});
        g.strokePath(cap, juce::PathStrokeType(.95f), top);
        g.addTransform(top);
        g.setColour(juce::Colour(0xfffafbf8));
        g.fillRoundedRectangle(-1.25f, -19.7f, 2.5f, 13.2f, .45f);
    }
};

inline void enclosure(juce::Graphics& g, juce::Rectangle<float> bounds, const Pedal& pedal, std::size_t index)
{
    const juce::Colour enamel(pedal.enamel);
    const juce::Colour ink(pedal.ink);
    const auto corner = index == 3 ? 17.f : index == 4 || index == 5 ? 11.f : 7.f;
    g.setColour(juce::Colour(0xff0c1112));
    g.fillRoundedRectangle(bounds, corner);
    auto bevel = bounds.reduced(1.f);
    g.setGradientFill({enamel.brighter(.37f), bevel.getTopLeft(), enamel.darker(.78f), bevel.getBottomRight(), false});
    g.fillRoundedRectangle(bevel, corner);

    const auto face = bevel.withLeft(bevel.getX() + 4.f).withRight(bevel.getRight() - 4.f)
                           .withTrimmedTop(3.f).withTrimmedBottom(7.f);
    juce::ColourGradient paint(enamel.brighter(.13f), face.getTopLeft(),
                               enamel.darker(.24f), face.getBottomRight(), false);
    paint.addColour(.56, enamel);
    g.setGradientFill(paint);
    g.fillRoundedRectangle(face, corner - 2.f);
    g.setColour(juce::Colours::white.withAlpha(.25f));
    g.drawRoundedRectangle(face, corner - 2.f, 1.f);

    {
        juce::Graphics::ScopedSaveState save(g);
        juce::Path mask;
        mask.addRoundedRectangle(face.reduced(2), corner - 2.f);
        g.reduceClipRegion(mask);
        juce::Random grain(197 + static_cast<int>(index) * 239);
        for (int i = 0; i < 940; ++i)
        {
            const float px = face.getX() + grain.nextFloat() * face.getWidth();
            const float py = face.getY() + grain.nextFloat() * face.getHeight();
            const auto bright = grain.nextBool();
            g.setColour((bright ? juce::Colours::white : juce::Colours::black).withAlpha(bright ? .078f : .073f));
            g.fillRect(px, py, index == 3 ? 3.3f : 1.1f, .75f);
        }
    }

    screw(g, face.getTopLeft().translated(8.f, 8.f), false);
    screw(g, face.getTopRight().translated(-8.f, 8.f), true);
    screw(g, face.getBottomLeft().translated(8.f, -9.f), true);
    screw(g, face.getBottomRight().translated(-8.f, -9.f), false);
    artMark(g, {15.f, bounds.getBottom() - 38.f, 38.f, 16.f},
            index, juce::Colour(pedal.accent).withAlpha(.46f));

    auto titles = face.toNearestInt().reduced(9, 0).withTrimmedTop(192);
    g.setColour(ink);
    g.setFont(juce::FontOptions(18.f, juce::Font::bold));
    g.drawFittedText(tr(pedal.name), titles.removeFromTop(19), juce::Justification::centred, 1);
    g.setFont(juce::FontOptions(11.f, juce::Font::bold));
    g.drawFittedText(tr(pedal.type), titles.removeFromTop(11), juce::Justification::centred, 1);
}
}
