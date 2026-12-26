#pragma once

#include "TrackBadge.h"
#include "ControlStyle.h"
#include "UiLanguage.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace studio
{
enum class BusBadge { output, mixer };

inline void drawBusBadgeGlyph(juce::Graphics& g, juce::Rectangle<int> bounds, BusBadge badge)
{
    const juce::Graphics::ScopedSaveState save(g);
    const auto scale = std::min(1.0f, std::min(bounds.getWidth(), bounds.getHeight()) / 24.0f);
    const auto centre = bounds.toFloat().getCentre();
    g.addTransform(juce::AffineTransform::scale(scale).translated(centre.x - 12.0f * scale, centre.y - 12.0f * scale));
    if (badge == BusBadge::mixer)
    {
        constexpr std::array positions {8.0f, 16.0f, 11.0f};
        for (size_t i = 0; i < positions.size(); ++i)
        {
            const auto x = 5.0f + static_cast<float>(i) * 7.0f;
            g.drawLine(x, 3.0f, x, 21.0f, 1.65f);
            g.fillRoundedRectangle(x - 2.7f, positions[i] - 1.8f, 5.4f, 3.6f, 0.9f);
        }
    }
    else
    {
        for (const auto x : {2.5f, 13.5f})
        {
            g.drawRoundedRectangle(x, 4.0f, 8.0f, 16.0f, 1.4f, 1.45f);
            g.fillEllipse(x + 3.0f, 7.1f, 2.0f, 2.0f);
            g.drawEllipse(x + 1.7f, 12.0f, 4.6f, 4.6f, 1.15f);
        }
    }
}

inline const char* trackBadgeName(TrackBadge badge)
{
    constexpr std::array names {
        "Track initial", "Acoustic Guitar", "Bass Guitar", "Piano", "Microphone", "Drums", "Synth", "Strings",
        "Brass", "Flute", "Headphones", "Speaker", "Waveform", "Sample", "Percussion", "Effects",
        "Electric Guitar", "Upright Bass", "Saxophone", "Harmonica", "Organ", "Accordion", "Tambourine",
        "Drum Machine", "Amplifier", "Loop", "Performance", "Ukulele", "Banjo", "Clarinet", "Harp",
        "Marimba", "Triangle", "Bell", "Turntable", "MIDI"
    };
    static_assert(names.size() == static_cast<size_t>(TrackBadge::count));
    return names[static_cast<size_t>(badge)];
}

inline juce::Path makeGuitarGlyph(TrackBadge badge)
{
    if (badge == TrackBadge::electricGuitar)
    {
        // Flying V silhouette from SVG Repo. The source is listed in README.md.
        return juce::Drawable::parseSVGPath(
            "M30.8 2.6l-1.4-1.4c-.3-.3-.9-.4-1.3-.1l-4.3 2.9c-.2.2-.4.4-.4.7c0 .3.1.6.3.8"
            "l-5.3 5.3L1.8 15.9c-.4.1-.7.5-.7.9c0 .4.2.8.6 1l9 3.5l3.5 9c.1.4.5.6.9.6c.4 0 .8-.3.9-.7"
            "L21.4 13l-2.5 2.5c-.4.4-1 .4-1.4 0c-.2-.2-.3-.5-.3-.7l7.9-7.9l1.4 1.4c.2.2.4.3.7.3"
            "c.4 0 .7-.2.8-.4l2.9-4.3c.3-.4.3-.9-.1-1.3z"
            "M15.8 20.5c-.4.4-1 .4-1.4 0l-2.9-2.9c-.4-.4-.4-1 0-1.4s1-.4 1.4 0l2.9 2.9c.4.4.4 1 0 1.4z");
    }

    // Simplified acoustic and bass silhouettes based on J_Alves's Openclipart drawings.
    const auto acoustic = badge == TrackBadge::acousticGuitar;
    auto guitar = juce::Drawable::parseSVGPath(acoustic
        ? "M10.8 5L10.2 1.4Q12 0 13.8 1.4L13.2 5L13.1 12Q18 10.6 17.8 14"
          "C17.7 16.1 16.6 16.4 18.3 18.9C20.5 22.4 17.2 25 12 25C6.8 25 3.5 22.4 5.7 18.9"
          "C7.4 16.4 6.3 16.1 6.2 14Q6 10.6 10.9 12Z"
        : "M10.9 5L10 1.1Q12.7-.5 14.3 1.3L13.4 5L13.1 16Q15.3 16 16.8 12.9"
          "Q18.1 12.1 18.3 15.2C18 17.1 17.6 17.7 18.7 20.1C20.1 23.2 17.2 25 12.4 25"
          "C7.6 25 5.1 23.3 6.1 20.4C7 18 7.3 17.2 6.2 14Q5.7 11.7 6.7 11"
          "Q7.4 11 8.1 13.6Q9 15.9 10.8 16Z");
    guitar.setUsingNonZeroWinding(false);
    if (acoustic)
        guitar.addEllipse(9.6f, 15, 4.8f, 4.8f);
    else
    {
        guitar.addRoundedRectangle(9.6f, 18, 5.8f, 1.25f, 0.4f);
        guitar.addRoundedRectangle(10.2f, 20.4f, 5.8f, 1.25f, 0.4f);
    }
    guitar.applyTransform(juce::AffineTransform::rotation(0.74f, 12, 12));
    return guitar;
}

inline void drawBadgeGlyph(juce::Graphics& g, juce::Rectangle<int> bounds, TrackBadge badge, const juce::String& initial)
{
    if (badge == TrackBadge::initial)
    {
        g.setFont(juce::FontOptions(std::min(18.0f, bounds.getHeight() * 0.65f), juce::Font::bold));
        g.drawText(initial, bounds, juce::Justification::centred, false);
        return;
    }

    const juce::Graphics::ScopedSaveState save(g);
    const auto scale = std::min(1.0f, std::min(bounds.getWidth(), bounds.getHeight()) / 30.0f);
    const auto centre = bounds.toFloat().getCentre();
    g.addTransform(juce::AffineTransform::scale(scale).translated(centre.x - 12.0f * scale, centre.y - 12.0f * scale));
    const auto line = [&](float x1, float y1, float x2, float y2) { g.drawLine(x1, y1, x2, y2, 1.55f); };
    const auto box = [&](float x, float y, float w, float h) { g.drawRoundedRectangle(x, y, w, h, 1.6f, 1.5f); };
    const auto oval = [&](float x, float y, float w, float h) { g.drawEllipse(x, y, w, h, 1.5f); };
    const auto stroke = [&](const juce::Path& path) { g.strokePath(path, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved)); };
    switch (badge)
    {
        case TrackBadge::acousticGuitar: case TrackBadge::electricGuitar: case TrackBadge::bassGuitar:
        {
            static const auto acoustic = makeGuitarGlyph(TrackBadge::acousticGuitar);
            static const auto electric = makeGuitarGlyph(TrackBadge::electricGuitar);
            static const auto bass = makeGuitarGlyph(TrackBadge::bassGuitar);
            const auto& guitar = badge == TrackBadge::acousticGuitar ? acoustic
                               : badge == TrackBadge::electricGuitar ? electric : bass;
            g.fillPath(guitar, guitar.getTransformToScaleToFit(0, 0, 24, 24, true));
            break;
        }
        case TrackBadge::strings: case TrackBadge::uprightBass:
        {
            const bool upright = badge == TrackBadge::uprightBass;
            if (!upright)
                g.addTransform(juce::AffineTransform::rotation(0.45f, 12, 12));
            const float neckEnd = upright ? 14.0f : 12.0f;
            const float base = upright ? 20.0f : 21.0f;
            const auto body = juce::Drawable::parseSVGPath(upright
                ? "M9 11C6 12 7 14 6 16C3 22 21 22 18 16C17 14 18 12 15 11"
                : "M10 9C7 8 6 10 8 13C9 15 5 15 5 18C5 22 19 22 19 18C19 15 15 15 16 13C18 10 17 8 14 9");
            stroke(body);
            box(11, 2, 2, neckEnd - 2);
            line(12, neckEnd, 12, base);
            if (upright)
                line(12, base, 12, 23);
            else
                line(20, 5, 20, 22);
            break;
        }
        case TrackBadge::piano: case TrackBadge::synth:
        {
            const auto top = badge == TrackBadge::synth ? 10.0f : 6.0f;
            box(3, 5, 18, 14);
            if (top > 6) { line(3, top, 21, top); g.fillEllipse(6, 6.5f, 1.5f, 1.5f); g.fillEllipse(9, 6.5f, 1.5f, 1.5f); }
            for (int x = 7; x <= 17; x += 5)
            {
                line(static_cast<float>(x), top, static_cast<float>(x), 19);
                g.fillRect(x - 1.25f, top, 2.5f, (19.0f - top) * 0.54f);
            }
            break;
        }
        case TrackBadge::microphone:
        {
            g.drawRoundedRectangle(9, 3, 6, 12, 3, 1.6f);
            juce::Path stand;
            stand.startNewSubPath(6.5f, 11);
            stand.cubicTo(6.5f, 22, 17.5f, 22, 17.5f, 11);
            stroke(stand);
            line(12, 18.5f, 12, 22); line(9, 22, 15, 22);
            break;
        }
        case TrackBadge::drums:
            oval(3, 7, 18, 6); line(3, 10, 3, 17); line(21, 10, 21, 17);
            { juce::Path rim; rim.startNewSubPath(3, 17); rim.cubicTo(3, 21, 21, 21, 21, 17); stroke(rim); }
            line(6, 12, 9, 19); line(15, 19, 18, 12); line(6, 3, 14, 8); line(19, 4, 13, 8);
            break;
        case TrackBadge::brass:
            line(3, 10, 18, 10); line(3, 14, 18, 14); line(2, 9, 2, 15);
            line(18, 10, 22, 6); line(18, 14, 22, 18); line(22, 6, 22, 18);
            line(8, 7, 8, 10); line(12, 7, 12, 10); box(7, 14, 9, 4);
            break;
        case TrackBadge::flute:
            g.addTransform(juce::AffineTransform::rotation(-0.65f, 12, 12));
            box(2, 9, 20, 6);
            for (int x = 5; x <= 18; x += 4) g.fillEllipse(static_cast<float>(x), 11, 1.8f, 1.8f);
            break;
        case TrackBadge::headphones:
        {
            juce::Path band; band.startNewSubPath(4, 16); band.cubicTo(1, 0, 23, 0, 20, 16); stroke(band);
            box(3, 13, 5, 7); box(16, 13, 5, 7);
            break;
        }
        case TrackBadge::speaker:
            box(6, 2.5f, 12, 19); oval(8.5f, 10, 7, 7); oval(10.4f, 5.3f, 3.2f, 3.2f);
            break;
        case TrackBadge::waveform:
        {
            constexpr std::array<float, 7> heights {2, 5, 3, 9, 6, 3, 1.5f};
            for (size_t i = 0; i < heights.size(); ++i)
                line(3 + 3.0f * i, 12 - heights[i], 3 + 3.0f * i, 12 + heights[i]);
            break;
        }
        case TrackBadge::sample:
        {
            box(3, 5, 18, 14);
            juce::Path play; play.addTriangle(9, 8, 16, 12, 9, 16); g.fillPath(play);
            break;
        }
        case TrackBadge::percussion:
        {
            juce::Path shaker; shaker.addEllipse(5, 2, 9, 10); shaker.applyTransform(juce::AffineTransform::rotation(0.6f, 9, 7));
            stroke(shaker); line(13, 10, 19, 21); line(15, 9, 21, 20);
            break;
        }
        case TrackBadge::effects:
            for (int i = 0; i < 3; ++i)
            {
                const auto x = 5.0f + 7 * i, y = 8.0f + (i == 1 ? 7.0f : 0.0f);
                line(x, 3, x, 21); g.fillRoundedRectangle(x - 2, y, 4, 4, 0.7f);
            }
            break;
        case TrackBadge::saxophone:
        {
            juce::Path tube;
            tube.startNewSubPath(5, 5);
            tube.cubicTo(5, 1, 12, 1, 12, 6);
            tube.lineTo(12, 16.5f);
            tube.cubicTo(12, 22, 20, 22, 20, 16);
            tube.lineTo(20, 11.5f);
            g.strokePath(tube, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.fillPath(juce::Drawable::parseSVGPath("M17 10h6l-2 5h-2z"));
            for (int y : {8, 12, 16}) line(9, static_cast<float>(y), 11, static_cast<float>(y));
            break;
        }
        case TrackBadge::harmonica:
            box(2, 7, 20, 10);
            line(3, 11, 21, 11);
            for (int x : {6, 10, 14, 18}) line(static_cast<float>(x), 11, static_cast<float>(x), 16);
            break;
        case TrackBadge::organ:
            box(3, 3, 18, 18);
            line(3, 9, 21, 9); line(3, 15, 21, 15);
            for (int x : {7, 12, 17})
            {
                line(static_cast<float>(x), 9, static_cast<float>(x), 14);
                line(static_cast<float>(x), 15, static_cast<float>(x), 20);
            }
            line(6, 6, 8, 6); line(11, 6, 13, 6); line(16, 6, 18, 6);
            break;
        case TrackBadge::accordion:
            box(2, 5, 5, 14); box(17, 5, 5, 14);
            line(7, 6, 17, 4); line(7, 18, 17, 20);
            for (int x : {10, 13, 16}) line(static_cast<float>(x), 6, static_cast<float>(x), 18);
            for (int y : {9, 12, 15}) line(3, static_cast<float>(y), 5, static_cast<float>(y));
            break;
        case TrackBadge::tambourine:
            oval(4, 4, 16, 16);
            oval(7.5f, 7.5f, 9, 9);
            for (float x : {5.0f, 17.0f})
                for (float y : {5.5f, 16.5f})
                    g.fillRoundedRectangle(x, y, 2.5f, 2, 0.6f);
            break;
        case TrackBadge::drumMachine:
            box(3, 4, 18, 16);
            line(6, 8, 12, 8);
            g.fillEllipse(16, 7, 1.8f, 1.8f);
            for (float y : {11.0f, 15.0f})
                for (float x : {6.0f, 10.5f, 15.0f})
                    g.fillRoundedRectangle(x, y, 2.8f, 2.4f, 0.5f);
            break;
        case TrackBadge::amplifier:
            box(3, 6, 18, 14); box(9, 3, 6, 3);
            line(3, 10, 21, 10);
            for (float x : {6.0f, 9.0f, 12.0f}) g.fillEllipse(x, 7, 1.3f, 1.3f);
            for (float y : {13.0f, 16.0f}) line(6, y, 18, y);
            break;
        case TrackBadge::loop:
        {
            juce::Path arrows;
            arrows.startNewSubPath(3, 10);
            arrows.cubicTo(4, 4, 12, 2, 18, 6);
            arrows.lineTo(21, 9);
            arrows.startNewSubPath(16, 9);
            arrows.lineTo(21, 9);
            arrows.lineTo(21, 4);
            arrows.startNewSubPath(21, 14);
            arrows.cubicTo(20, 20, 12, 22, 6, 18);
            arrows.lineTo(3, 15);
            arrows.startNewSubPath(8, 15);
            arrows.lineTo(3, 15);
            arrows.lineTo(3, 20);
            stroke(arrows);
            break;
        }
        case TrackBadge::performance:
        {
            g.fillEllipse(9.7f, 3.2f, 4.6f, 4.6f);
            juce::Path performer;
            performer.startNewSubPath(4, 5);
            performer.lineTo(8, 10);
            performer.lineTo(16, 10);
            performer.lineTo(20, 5);
            performer.startNewSubPath(12, 10);
            performer.lineTo(12, 15);
            performer.startNewSubPath(8, 20.5f);
            performer.lineTo(12, 15);
            performer.lineTo(16, 20.5f);
            g.strokePath(performer, juce::PathStrokeType(1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            line(4, 22, 20, 22);
            break;
        }
        case TrackBadge::ukulele:
        {
            g.addTransform(juce::AffineTransform::rotation(0.7f, 12, 12));
            juce::Path body;
            body.startNewSubPath(9, 12);
            body.cubicTo(5, 12, 9, 15, 6.5f, 18);
            body.cubicTo(3, 23.5f, 21, 23.5f, 17.5f, 18);
            body.cubicTo(15, 15, 19, 12, 15, 12);
            stroke(body);
            box(10, 3, 4, 12);
            oval(10.5f, 15.2f, 3, 3);
            line(9, 20, 15, 20);
            break;
        }
        case TrackBadge::banjo:
            g.addTransform(juce::AffineTransform::rotation(0.64f, 12, 12));
            oval(6, 12, 12, 11);
            line(10.5f, 3, 10.5f, 17);
            line(13.5f, 3, 13.5f, 17);
            line(10.5f, 3, 13.5f, 3);
            line(9, 18, 15, 18);
            break;
        case TrackBadge::clarinet:
            g.addTransform(juce::AffineTransform::rotation(0.60f, 12, 12));
            line(11, 2, 11, 5);
            box(10, 5, 4, 13);
            line(10, 18, 8, 22);
            line(14, 18, 16, 22);
            line(8, 22, 16, 22);
            for (const auto y : {8.0f, 12.0f, 16.0f})
            {
                line(14, y, 16, y);
                g.fillEllipse(16, y - 0.9f, 1.8f, 1.8f);
            }
            break;
        case TrackBadge::harp:
        {
            juce::Path frame;
            frame.startNewSubPath(4, 5);
            frame.quadraticTo(7, 0.5f, 11, 4);
            frame.quadraticTo(16, 9, 21, 9);
            frame.lineTo(16, 21);
            frame.lineTo(5, 21);
            frame.closeSubPath();
            stroke(frame);
            for (const auto x : {8.0f, 11.0f, 14.0f, 17.0f})
                g.drawLine(x, x * 0.68f - 2.0f, x, x == 17 ? 18.4f : 20.8f, 0.85f);
            break;
        }
        case TrackBadge::marimba:
            for (int i = 0; i < 5; ++i)
            {
                const auto x = 3.0f + 4.2f * i;
                const auto height = 13.0f - 1.6f * i;
                g.fillRoundedRectangle(x, 12.0f - height * 0.5f, 2.5f, height, 0.5f);
            }
            line(2, 11, 22, 11);
            line(2, 13, 22, 13);
            break;
        case TrackBadge::triangle:
        {
            juce::Path triangle;
            triangle.startNewSubPath(18, 19);
            triangle.lineTo(3, 19);
            triangle.lineTo(12, 4);
            triangle.lineTo(20, 17);
            stroke(triangle);
            line(21, 10, 15, 17);
            break;
        }
        case TrackBadge::bell:
        {
            juce::Path bell;
            bell.startNewSubPath(4, 17);
            bell.quadraticTo(7, 15, 7, 10);
            bell.cubicTo(7, 3.5f, 17, 3.5f, 17, 10);
            bell.quadraticTo(17, 15, 20, 17);
            bell.lineTo(4, 17);
            stroke(bell);
            g.fillEllipse(10.5f, 18.5f, 3, 3);
            line(12, 3, 12, 5);
            break;
        }
        case TrackBadge::turntable:
            box(2, 4, 20, 16);
            oval(4.5f, 6.5f, 11, 11);
            g.fillEllipse(9, 11, 2, 2);
            line(18.5f, 7, 18.5f, 13);
            line(18.5f, 13, 15, 16);
            break;
        case TrackBadge::midi:
        {
            constexpr std::array<juce::Point<float>, 5> pins {{
                {6.5f, 12.5f}, {8.5f, 16}, {12, 17.5f}, {15.5f, 16}, {17.5f, 12.5f}
            }};
            oval(3, 3, 18, 18);
            for (const auto pin : pins)
                g.fillEllipse(pin.x - 1, pin.y - 1, 2, 2);
            line(11, 5, 13, 5);
            break;
        }
        case TrackBadge::initial: case TrackBadge::count: break;
    }
}

inline juce::Path makePluginBadgeGlyph()
{
    juce::Path plug;
    plug.startNewSubPath(5, 9);
    plug.lineTo(19, 9);
    plug.lineTo(17.5f, 14.5f);
    plug.quadraticTo(16, 18, 12, 18);
    plug.quadraticTo(8, 18, 6.5f, 14.5f);
    plug.closeSubPath();
    plug.startNewSubPath(9, 9);
    plug.lineTo(9, 4);
    plug.startNewSubPath(15, 9);
    plug.lineTo(15, 4);
    plug.startNewSubPath(12, 18);
    plug.lineTo(12, 21);
    return plug;
}

inline void drawBadgeFrame(juce::Graphics& g, juce::Rectangle<int> bounds, juce::Colour tint, bool highlight = false)
{
    const auto area = bounds.toFloat().reduced(0.5f);
    const auto radius = std::min(9.0f, area.getHeight() * 0.25f);
    g.setColour(juce::Colour(0xff1d2430).interpolatedWith(tint, highlight ? 0.98f : 0.80f));
    g.fillRoundedRectangle(area, radius);
    g.setColour(tint.brighter(highlight ? 1.3f : 0.62f));
    g.drawRoundedRectangle(area, radius, highlight ? 1.6f : 1.0f);
    g.setColour(juce::Colour(0xffe7ebf1));
}

class TrackBadgeButton final : public juce::Button
{
public:
    TrackBadgeButton() : Button("Track icon")
    {
        setWantsKeyboardFocus(false);
        setUiTooltip(*this, "Track icon");
    }

    void update(TrackBadge value, const juce::String& letter, juce::Colour colour)
    {
        bus.reset();
        badge = value;
        initial = letter;
        tint = colour;
        repaint();
    }

    void update(BusBadge value, juce::Colour colour)
    {
        bus = value;
        tint = colour;
        setUiTitle(*this, value == BusBadge::mixer ? "Mixer" : "Master output");
        setUiTooltip(*this, value == BusBadge::mixer ? "Mixer" : "Master output");
        repaint();
    }

    void setGlyph(juce::Path shape)
    {
        glyph = std::move(shape);
        repaint();
    }

    void paintButton(juce::Graphics& g, bool hovered, bool pressed) override
    {
        const auto highlight = getToggleState() || (isEnabled() && (hovered || pressed));
        drawBadgeFrame(g, getLocalBounds(), tint, highlight);
        if (!glyph.isEmpty())
        {
            const auto centre = getLocalBounds().getCentre().toFloat();
            g.strokePath(glyph, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                         juce::AffineTransform::translation(centre.x - 12, centre.y - 12));
        }
        else if (bus)
            drawBusBadgeGlyph(g, getLocalBounds(), *bus);
        else
            drawBadgeGlyph(g, getLocalBounds(), badge, initial);
    }

private:
    TrackBadge badge = TrackBadge::initial;
    std::optional<BusBadge> bus;
    juce::Path glyph;
    juce::String initial;
    juce::Colour tint;
};

class TrackBadgePicker final : public juce::Component
{
public:
    TrackBadgePicker(TrackBadge selected, const juce::String& initial, juce::Colour tint)
    {
        using Badge = TrackBadge;
        constexpr std::array choices {
            Badge::initial, Badge::acousticGuitar, Badge::electricGuitar, Badge::bassGuitar, Badge::piano,
            Badge::microphone, Badge::drums, Badge::synth, Badge::organ, Badge::drumMachine,
            Badge::strings, Badge::uprightBass, Badge::brass, Badge::saxophone, Badge::flute,
            Badge::harmonica, Badge::accordion, Badge::percussion, Badge::tambourine, Badge::amplifier,
            Badge::headphones, Badge::speaker, Badge::waveform, Badge::sample, Badge::effects,
            Badge::loop, Badge::performance, Badge::ukulele, Badge::banjo, Badge::clarinet, Badge::harp,
            Badge::marimba, Badge::triangle, Badge::bell, Badge::turntable, Badge::midi
        };
        static_assert(choices.size() == static_cast<size_t>(TrackBadge::count));
        static_assert(choices.size() == columns * columns);
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            auto& button = buttons[i];
            const auto badge = choices[i];
            button.update(badge, initial, tint);
            button.setToggleState(badge == selected, juce::dontSendNotification);
            setUiTitle(button, trackBadgeName(badge));
            setUiTooltip(button, trackBadgeName(badge));
            button.onClick = [this, badge] {
                if (chosen) chosen(badge);
                if (auto* callout = findParentComponentOfClass<juce::CallOutBox>()) callout->dismiss();
            };
            addAndMakeVisible(button);
        }
        constexpr auto size = 2 * padding + columns * buttonSize + (columns - 1) * gap;
        setSize(size, size);
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        for (size_t i = 0; i < buttons.size(); ++i)
            buttons[i].setBounds(padding + static_cast<int>(i % columns) * (buttonSize + gap),
                                 padding + static_cast<int>(i / columns) * (buttonSize + gap), buttonSize, buttonSize);
    }

    std::function<void(TrackBadge)> chosen;

private:
    static constexpr int columns = 6, padding = 10, buttonSize = 43, gap = 4;
    std::array<TrackBadgeButton, static_cast<size_t>(TrackBadge::count)> buttons;
    juce::TooltipWindow tooltips {this, 450};
};
}
