#pragma once

#include "../Shared/Ui/VisualizationButton.h"
#include "../Shared/Ui/VintageMeterFace.h"
#include "../Shared/Ui/FaderControls.h"
#include <span>

namespace studio
{
enum class TunerStyle { harmonics, needle, bubble, lamps, strobe, dial, balance, arrows, history, ruler };
inline constexpr std::array tunerStyles {"Harmonics", "Needle meter", "Bubble level", "LED strip", "Strobe",
                                        "Dial", "Balance", "Arrows", "Pitch history", "Ruler"};

namespace tunerDisplay
{
using Area = juce::Rectangle<float>;
using Point = juce::Point<float>;
inline const juce::Colour phosphor {0xff84edbb}, amber {0xffffc266}, hot {0xffff7a55};

inline void stroke(juce::Graphics& g, const juce::Path& path, float width)
{
    g.strokePath(path, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

inline void glass(juce::Graphics& g, Area area, juce::Colour tint, float radius)
{
    g.setColour(juce::Colour(0xff080e13));
    g.fillRoundedRectangle(area.translated(0.f, 1.f), radius);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff172126).interpolatedWith(tint, .08f),
        juce::Colour(0xff090f13), area));
    g.fillRoundedRectangle(area, radius);
    g.setColour(tint.withAlpha(.23f));
    g.drawRoundedRectangle(area.reduced(.25f), radius, .5f);
}

inline void scaleLabels(juce::Graphics& g, float y, juce::Colour ink)
{
    g.setFont(juce::FontOptions(3.9f, juce::Font::bold));
    g.setColour(ink);
    g.drawText("-50", Area{3, y, 16, 6}, juce::Justification::centred);
    g.drawText("0", Area{42, y, 16, 6}, juce::Justification::centred);
    g.drawText("+50", Area{81, y, 16, 6}, juce::Justification::centred);
}

inline void lamp(juce::Graphics& g, Area lens, juce::Colour tint, bool lit)
{
    if (lit)
    {
        g.setColour(tint.withAlpha(.20f));
        g.fillRoundedRectangle(lens.expanded(1), 1.3f);
    }
    const auto body = lit ? tint : juce::Colour(0xff101719).interpolatedWith(tint, .19f);
    g.setGradientFill(juce::ColourGradient::vertical(body.brighter(.3f), body.darker(.36f), lens));
    g.fillRoundedRectangle(lens, .7f);
    g.setColour(body.brighter(.45f).withAlpha(.65f));
    g.drawHorizontalLine(juce::roundToInt(lens.getY() + 1.f), lens.getX() + .5f, lens.getRight() - .5f);
}

inline void needle(juce::Graphics& g, Area bounds, float value, bool signal, bool tuned)
{
    bounds = bounds.reduced(1.0f, 3.0f);
    const auto height = std::min(bounds.getHeight(), bounds.getWidth() * vintageMeterHeightToWidth);
    const auto bezel = bounds.withSizeKeepingCentre(height / vintageMeterHeightToWidth, height);
    const auto meter = paintVintageMeterHousing(g, bezel);
    const auto face = meter.paper;
    const VintageMeterSweep geometry(meter);

    juce::Path sweep;
    sweep.startNewSubPath(geometry.point(-1.0f));
    for (int i = -39; i <= 40; ++i)
        sweep.lineTo(geometry.point(i / 40.0f));
    g.setColour(vintageMeterInk);
    stroke(g, sweep, .95f);
    const juce::Font scaleFont{juce::FontOptions(std::clamp(face.getHeight() * .13f, 8.f, 12.f))};
    g.setFont(scaleFont);
    for (int i = -10; i <= 10; ++i)
    {
        const bool major = i % 5 == 0;
        const auto mark = i / 10.f;
        g.setColour(i == 0 ? juce::Colour(0xff4d6c32) :
            std::abs(i) >= 9 ? vintageMeterNeedle : vintageMeterInk);
        const auto tip = geometry.point(mark);
        g.drawLine({geometry.point(mark, major ? .87f : .94f), tip}, major ? 1.2f : .65f);
        if (major)
        {
            const auto label = (i > 0 ? "+" : "") + juce::String(5 * i);
            const auto width = juce::GlyphArrangement::getStringWidth(scaleFont, label) + 1.0f;
            g.drawText(label, geometry.labelBounds(tip, width, scaleFont.getHeight()), juce::Justification::centred, false);
        }
    }
    g.setFont(juce::FontOptions(std::clamp(face.getHeight() * .17f, 8.f, 14.f), juce::Font::bold));
    g.setColour(vintageMeterInk.withAlpha(.8f));
    g.drawText(tr("Cents"), face.withHeight(face.getHeight() * .22f).withBottomY(face.getBottom() - face.getHeight() * .10f),
               juce::Justification::centred);
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(face.getSmallestIntegerContainer().reduced(1));
        const auto tip = geometry.point(signal ? value : -1.0f, .99f);
        const auto pivot = geometry.pivot;
        g.setColour(juce::Colours::black.withAlpha(.27f));
        g.drawLine({pivot.translated(1.4f, 0.f), tip.translated(1.4f, 0.f)}, 1.7f);
        g.setColour(vintageMeterNeedle.withMultipliedAlpha(signal ? 1.f : .45f));
        g.drawLine({pivot, tip}, 1.45f);
        paintVintageMeterGlass(g, face);
    }
    const auto indicator = Area{6.f, 6.f}.withCentre(meter.lip.getCentre());
    lamp(g, indicator, phosphor, tuned);
}

inline void bubble(juce::Graphics& g, float value, bool signal)
{
    const Area mount {3.f, 11.f, 94.f, 26.f};
    glass(g, mount, juce::Colour(0xff749d79), 12.f);
    const auto tube = mount.reduced(3.f, 2.7f);
    const auto radius = tube.getHeight() * .5f;
    auto liquid = juce::ColourGradient::vertical(juce::Colour(0xff455918), juce::Colour(0xff344d16), tube);
    liquid.addColour(.27, juce::Colour(0xffa5ba41));
    liquid.addColour(.62, juce::Colour(0xff779720));
    g.setGradientFill(liquid);
    g.fillRoundedRectangle(tube, radius);

    {
        juce::Graphics::ScopedSaveState clip(g);
        juce::Path vial;
        vial.addRoundedRectangle(tube, radius);
        g.reduceClipRegion(vial);
        const auto pocket = Area{11.8f, 16.4f}.withCentre(Point{50.f + 35.f * value, tube.getCentreY()});
        juce::Path air;
        air.startNewSubPath(pocket.getX() + 2.9f, pocket.getY());
        air.cubicTo(pocket.getX() - 1.2f, pocket.getY() + 3.f, pocket.getX() - 1.2f, pocket.getBottom() - 3.f,
                    pocket.getX() + 2.9f, pocket.getBottom());
        air.quadraticTo(pocket.getCentreX(), pocket.getBottom() + 1.7f, pocket.getRight() - 2.9f, pocket.getBottom());
        air.cubicTo(pocket.getRight() + 1.2f, pocket.getBottom() - 3.f, pocket.getRight() + 1.2f, pocket.getY() + 3.f,
                    pocket.getRight() - 2.9f, pocket.getY());
        air.quadraticTo(pocket.getCentreX(), pocket.getY() - 1.7f, pocket.getX() + 2.9f, pocket.getY());
        air.closeSubPath();
        const auto opacity = signal ? 1.f : .56f;
        auto lens = juce::ColourGradient::vertical(juce::Colour(0xffe6f4a6).withAlpha(opacity),
            juce::Colour(0xff95a26a).withAlpha(opacity), pocket);
        lens.addColour(.25, juce::Colour(0xffeefaaf).withAlpha(opacity));
        lens.addColour(.78, juce::Colour(0xff9bab53).withAlpha(opacity));
        g.setGradientFill(lens);
        g.fillPath(air);
        g.setColour(juce::Colour(0xff263821).withAlpha(opacity * .85f));
        stroke(g, air, .66f);
        g.setColour(juce::Colour(0xfff2fad2).withAlpha(opacity * .7f));
        g.fillEllipse(pocket.getX() + 2.3f, pocket.getY() + 1.4f, 4.2f, 1.15f);

        const auto reflection = tube.withHeight(6.f);
        g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xfff4ffaf).withAlpha(.53f),
            juce::Colours::transparentWhite, reflection));
        g.fillRect(reflection);
        for (float x : {43.1f, 56.9f})
        {
            g.setColour(juce::Colour(0xff263818));
            g.drawLine(x, tube.getY(), x, tube.getBottom(), .86f);
            g.setColour(juce::Colour(0xffd2de82).withAlpha(.43f));
            g.drawLine(x + .54f, tube.getY(), x + .54f, tube.getBottom(), .35f);
        }
    }
    g.setColour(juce::Colour(0xffbec68c).withAlpha(.75f));
    g.drawRoundedRectangle(tube, radius, .55f);
    scaleLabels(g, 39.f, juce::Colour(0xffaabe9a));
}

inline void leds(juce::Graphics& g, float value, bool signal, bool tuned)
{
    const Area track {3.f, 17.f, 94.f, 16.f};
    paintFaderRail(g, track, .85f);
    auto row = track.reduced(3.f, 3.f);
    constexpr int side = 12;
    const auto stride = row.getWidth() / (2 * side + 1);
    const auto active = juce::roundToInt(side * value);
    for (int i = -side; i <= side; ++i)
    {
        const auto distance = std::abs(i) / static_cast<float>(side);
        const auto tint = distance < .5f ? phosphor.interpolatedWith(amber, distance * 2.f)
                                         : amber.interpolatedWith(hot, (distance - .5f) * 2.f);
        const bool lit = signal && (i == 0 ? tuned : i > 0 ? i <= active : i >= active);
        lamp(g, row.removeFromLeft(stride).reduced(.39f, i == 0 ? 0.f : .86f), tint, lit);
    }
    scaleLabels(g, 36.f, juce::Colour(0xffa8b9b9));
}

inline void strobe(juce::Graphics& g, float phase, bool signal, bool tuned)
{
    const Area frame {3, 3, 94, 44};
    glass(g, frame, amber, 3.f);
    const auto ink = tuned ? phosphor : amber;
    for (int band = 0; band < 3; ++band)
    {
        const Area row {7, 7.f + 12.f * band, 86, 10.f};
        g.setColour(juce::Colour(0xff0c1010));
        g.fillRoundedRectangle(row, 1.3f);
        if (!signal) continue;
        const auto period = 16.f / (band + 1);
        const auto offset = period * phase;
        g.setColour(ink.withAlpha(.21f));
        g.fillRect(row);
        for (float x = row.getX() + offset - period; x < row.getRight(); x += period)
        {
            const auto bar = row.getIntersection({x, row.getY(), period * .44f, row.getHeight()});
            g.setGradientFill(juce::ColourGradient::vertical(ink.withAlpha(.94f), ink.darker(.5f), bar));
            g.fillRect(bar);
        }
        g.setColour(juce::Colours::black.withAlpha(.34f));
        for (int scan = 2; scan < 10; scan += 2)
            g.drawLine(row.getX(), row.getY() + scan, row.getRight(), row.getY() + scan, .25f);
    }
}

inline void dial(juce::Graphics& g, float value, bool signal, bool tuned)
{
    const Point pivot {50.f, 25.f};
    const auto caseBounds = Area{46.f, 46.f}.withCentre(pivot);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xffadb3b7), juce::Colour(0xff353c43), caseBounds));
    g.fillEllipse(caseBounds);
    const auto face = caseBounds.reduced(1.8f);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xff293743), juce::Colour(0xff0b1218), face));
    g.fillEllipse(face);
    constexpr float sweep = 2.35f, radius = 18.8f;
    g.setColour(phosphor.withAlpha(tuned ? .91f : .36f));
    juce::Path target;
    target.addCentredArc(pivot.x, pivot.y, radius, radius, 0, -.142f, .142f, true);
    stroke(g, target, .8f);
    g.setFont(juce::FontOptions(3.2f));
    for (int i = -10; i <= 10; ++i)
    {
        const auto angle = sweep * i / 10.f;
        const auto major = i % 5 == 0;
        const auto tip = pivot.getPointOnCircumference(radius, angle);
        g.setColour(i == 0 ? phosphor : juce::Colour(0xffced7d9));
        g.drawLine({tip, pivot.getPointOnCircumference(major ? 16.f : 17.6f, angle)}, major ? .62f : .4f);
        if (major)
        {
            const auto label = (i > 0 ? "+" : "") + juce::String(5 * i);
            g.drawText(label, Area{9.f, 5.f}.withCentre(pivot.getPointOnCircumference(13.3f, angle)),
                       juce::Justification::centred);
        }
    }
    if (signal)
    {
        g.setColour(tuned ? phosphor : amber);
        const auto angle = value * sweep;
        const auto tip = pivot.getPointOnCircumference(17.7f, angle);
        juce::Path pointer;
        pointer.addTriangle(tip, pivot.getPointOnCircumference(10.5f, angle - .105f),
                           pivot.getPointOnCircumference(10.5f, angle + .105f));
        g.fillPath(pointer);
    }
    g.setColour(juce::Colour(0xff070c10));
    g.fillEllipse(Area{12.f, 12.f}.withCentre(pivot));
    lamp(g, Area{4.5f, 2.1f}.withCentre(pivot), phosphor, tuned);
}

inline void balance(juce::Graphics& g, float value, bool tuned)
{
    const Point pivot {50.f, 22.f};
    const auto gradient = juce::ColourGradient::vertical(juce::Colour(0xffe3c295), 41.f, juce::Colour(0xff584333), 49.f);
    g.setGradientFill(gradient);
    g.fillRoundedRectangle(37.f, 40.f, 26.f, 4.6f, 1.4f);
    g.setColour(juce::Colour(0xffa4805a));
    g.fillRoundedRectangle(48.4f, 21.f, 3.2f, 20.f, 1.6f);
    const auto rise = 10.f * value;
    const Point left {20.f, pivot.y + rise}, right {80.f, pivot.y - rise};
    g.setColour(juce::Colour(0xff201811));
    g.drawLine({left.translated(0, 1.1f), right.translated(0, 1.1f)}, 2.5f);
    g.setColour(juce::Colour(0xffd5bc94));
    g.drawLine({left, right}, 1.65f);
    for (auto top : {left, right})
    {
        g.setColour(juce::Colour(0xffc0a47f));
        const auto bottom = top.translated(0, 8.4f);
        g.drawLine({top, bottom.translated(-5.5f, 0)}, .52f);
        g.drawLine({top, bottom.translated(5.5f, 0)}, .52f);
        g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xffdfbf89), bottom.y,
                                                        juce::Colour(0xff654c38), bottom.y + 4.f));
        g.fillRoundedRectangle(Area{12.5f, 3.2f}.withCentre(bottom.translated(0.f, 1.f)), 1.45f);
    }
    g.setColour(juce::Colour(0xff4c3a26));
    g.fillEllipse(Area{6.8f, 6.8f}.withCentre(pivot));
    g.setColour(juce::Colour(0xffc6a277));
    g.drawEllipse(Area{6.2f, 6.2f}.withCentre(pivot), .62f);
    lamp(g, Area{2.6f, 2.6f}.withCentre(pivot), phosphor, tuned);
}

inline void arrows(juce::Graphics& g, float value, bool signal, bool tuned)
{
    glass(g, {5, 10, 90, 29}, juce::Colour(0xff9eafad), 4.f);
    for (int side : {-1, 1})
    {
        const auto center = 50.f + 25.f * side;
        const auto lit = signal && !tuned && value * side > 0.f;
        const auto shade = lit ? amber : juce::Colour(0xff304244);
        juce::Path glyph;
        glyph.startNewSubPath(center - 8.f * side, 24.5f);
        glyph.lineTo(center + 1.f * side, 17.4f);
        glyph.lineTo(center + 8.f * side, 17.4f);
        glyph.lineTo(center - 1.f * side, 24.5f);
        glyph.lineTo(center + 8.f * side, 31.6f);
        glyph.lineTo(center + 1.f * side, 31.6f);
        glyph.closeSubPath();
        if (lit)
        {
            g.setColour(amber.withAlpha(.22f));
            stroke(g, glyph, 2.f);
        }
        g.setGradientFill(juce::ColourGradient::vertical(shade.brighter(.28f), shade.darker(.5f), glyph.getBounds()));
        g.fillPath(glyph);
    }
    lamp(g, {47.8f, 22.3f, 4.4f, 4.4f}, phosphor, tuned);
}

inline void history(juce::Graphics& g, std::span<const float> samples)
{
    glass(g, {2, 2, 96, 46}, phosphor, 3.f);
    const Area graph {13.f, 6.f, 81.f, 38.f};
    g.setColour(phosphor.withAlpha(.085f));
    g.fillRect(graph.withSizeKeepingCentre(graph.getWidth(), 2.28f));
    for (int i = 0; i <= 8; ++i)
    {
        const auto x = graph.getX() + i * graph.getWidth() / 8;
        g.setColour(phosphor.withAlpha(i == 8 ? .38f : .14f));
        g.drawLine(x, graph.getY(), x, graph.getBottom(), .35f);
    }
    for (int i = 0; i <= 4; ++i)
    {
        const auto y = graph.getY() + i * graph.getHeight() / 4;
        g.setColour(phosphor.withAlpha(i == 2 ? .36f : .16f));
        g.drawLine(graph.getX(), y, graph.getRight(), y, .36f);
    }
    g.setFont(juce::FontOptions(3.15f));
    g.setColour(phosphor.withAlpha(.73f));
    g.drawText("+50", Area{3, 4, 9, 6}, juce::Justification::centredRight);
    g.drawText("0", Area{3, 22, 9, 6}, juce::Justification::centredRight);
    g.drawText("-50", Area{3, 40, 9, 6}, juce::Justification::centredRight);
    juce::Path trace;
    Point end;
    bool connected = false;
    for (size_t i = 0; i < samples.size(); ++i)
    {
        if (!std::isfinite(samples[i])) { connected = false; continue; }
        end = {graph.getX() + graph.getWidth() * static_cast<float>(i) / std::max<size_t>(1, samples.size() - 1),
               graph.getCentreY() - std::clamp(samples[i] / 50.f, -1.f, 1.f) * graph.getHeight() * .5f};
        if (connected) trace.lineTo(end); else trace.startNewSubPath(end);
        connected = true;
    }
    g.setColour(phosphor.withAlpha(.18f));
    stroke(g, trace, 1.8f);
    g.setColour(phosphor);
    stroke(g, trace, .64f);
    if (connected) g.fillEllipse(Area{1.65f, 1.65f}.withCentre(end));
}

inline void ruler(juce::Graphics& g, float value, bool signal, bool tuned)
{
    const Area track {3, 13, 94, 22};
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colour(0xffd4d9d6), juce::Colour(0xff767e7d), track));
    g.fillRoundedRectangle(track, 1.6f);
    g.setColour(juce::Colour(0xff353d40));
    g.drawRoundedRectangle(track.reduced(.25f), 1.6f, .55f);
    g.drawLine(7.f, 29.f, 93.f, 29.f, .5f);
    for (int i = -10; i <= 10; ++i)
    {
        const auto x = 50.f + i * 4.3f;
        const auto high = i % 5 == 0;
        g.drawLine(x, 29.f, x, high ? 17.3f : i % 2 == 0 ? 20.f : 24.f, high ? .7f : .45f);
    }
    scaleLabels(g, 28.5f, juce::Colour(0xff1c272a));
    if (signal)
    {
        const auto x = 50.f + value * 43.f;
        juce::Path cursor;
        cursor.addTriangle(x, 16.5f, x - 2.9f, 8.f, x + 2.9f, 8.f);
        g.setColour(tuned ? phosphor : amber);
        g.fillPath(cursor);
        g.drawLine(x, 16.5f, x, 28.8f, .55f);
    }
}
}

inline void paintTunerStyle(juce::Graphics& g, juce::Rectangle<float> bounds, TunerStyle style,
                            std::optional<double> cents, float phase, std::span<const float> history)
{
    if (bounds.isEmpty()) return;
    const auto value = std::clamp(static_cast<float>(cents.value_or(0) / 50), -1.f, 1.f);
    const auto signal = cents.has_value();
    const auto tuned = signal && std::abs(*cents) < 3;
    if (style == TunerStyle::needle)
    {
        tunerDisplay::needle(g, bounds, value, signal, tuned);
        return;
    }
    if (style == TunerStyle::dial)
    {
        const auto size = std::min(bounds.getWidth() * .5f, bounds.getHeight());
        bounds = bounds.withSizeKeepingCentre(2.f * size, size);
    }
    juce::Graphics::ScopedSaveState transform(g);
    g.addTransform(juce::AffineTransform::scale(bounds.getWidth() / 100.f, bounds.getHeight() / 50.f)
                   .translated(bounds.getX(), bounds.getY()));
    switch (style)
    {
        case TunerStyle::bubble: tunerDisplay::bubble(g, value, signal); break;
        case TunerStyle::lamps: tunerDisplay::leds(g, value, signal, tuned); break;
        case TunerStyle::strobe: tunerDisplay::strobe(g, phase, signal, tuned); break;
        case TunerStyle::dial: tunerDisplay::dial(g, value, signal, tuned); break;
        case TunerStyle::balance: tunerDisplay::balance(g, value, tuned); break;
        case TunerStyle::arrows: tunerDisplay::arrows(g, value, signal, tuned); break;
        case TunerStyle::history: tunerDisplay::history(g, history); break;
        case TunerStyle::ruler: tunerDisplay::ruler(g, value, signal, tuned); break;
        case TunerStyle::harmonics:
        case TunerStyle::needle: break;
    }
}

class TunerStyleButton final : public juce::Button
{
public:
    explicit TunerStyleButton(size_t index) : Button(tunerStyles[index]), style(static_cast<TunerStyle>(index))
    {
        setUiTitle(*this, tunerStyles[index]);
        setUiTooltip(*this, tunerStyles[index]);
        setToggleable(true);
        setWantsKeyboardFocus(true);
    }
private:
    void paintButton(juce::Graphics& g, bool hovered, bool down) override
    {
        juce::Graphics::ScopedSaveState state(g);
        paintAnalysisVisualizationButton(g, *this, accent, hovered, down, hasKeyboardFocus(false));
        juce::Path glyph;
        switch (style)
        {
            case TunerStyle::harmonics:
                glyph.startNewSubPath(0, 8); glyph.cubicTo(4,-4, 7,20, 11,8); glyph.quadraticTo(14,0,16,8); break;
            case TunerStyle::needle:
                glyph.startNewSubPath(1,9); glyph.quadraticTo(8,-3,15,9);
                glyph.startNewSubPath(8,13); glyph.lineTo(12,6); break;
            case TunerStyle::bubble:
                g.drawRoundedRectangle(0.5f,4,15,8,4,1.2f); g.fillEllipse(7,6,4,4); return;
            case TunerStyle::lamps:
                for (int i=0; i<5; ++i) g.fillRoundedRectangle(i*3.2f, i==2 ? 3.f : 5.f, 2, i==2 ? 10.f : 6.f, 0.7f);
                return;
            case TunerStyle::strobe:
                for (int y=0; y<3; ++y)
                    for (int x=0; x<3; ++x) g.fillRect(1.f+x*5+(y%2), 2.f+y*4, 2.5f, 2.f);
                return;
            case TunerStyle::dial:
                g.drawEllipse(1,1,14,14,1.2f); g.fillEllipse(9,3,3,3); return;
            case TunerStyle::balance:
                glyph.startNewSubPath(1,10); glyph.lineTo(15,6); glyph.addTriangle(8,9,5,14,11,14); break;
            case TunerStyle::arrows:
                glyph.addTriangle(0,8,5,4,5,12); glyph.addTriangle(16,8,11,4,11,12);
                g.fillPath(glyph); return;
            case TunerStyle::history:
                glyph.startNewSubPath(0,12); glyph.lineTo(3,7); glyph.lineTo(6,10); glyph.lineTo(10,3);
                glyph.lineTo(13,6); glyph.lineTo(16,5); break;
            case TunerStyle::ruler:
                g.drawLine(0,12,16,12,1.2f);
                for (int i=0; i<5; ++i) g.drawLine(1.f+3.5f*i, i%2==0 ? 4.f : 7.f, 1.f+3.5f*i,12,1.2f);
                return;
        }
        g.strokePath(glyph, juce::PathStrokeType(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    TunerStyle style;
};
}
