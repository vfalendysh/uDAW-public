#pragma once

#include "Helix13.h"

namespace studio::helix13
{
inline const std::array<juce::Colour, 4> laneColours {
    juce::Colour(0xffefa780), juce::Colour(0xffc6b0ec), juce::Colour(0xff91c8df), reverbLab::amber
};

// The editor follows the last sounded event. Animation never drives the audio clock.
struct WheelMotion
{
    struct Ring
    {
        float position = 0;
        int target = -1;
        float offset = 0;
        double started = 0;

        bool update(int next, int count, double now)
        {
            if (target < 0)
            {
                target = next;
                position = static_cast<float>(next);
                return true;
            }
            if (offset == 0 && target == next) return false;

            // Evaluate the old trajectory before redirecting mid-turn. Measuring
            // from the nearest equivalent angle also handles both cycle seams.
            const float t = juce::jlimit(0.f, 1.f, static_cast<float>((now - started) / 125.0));
            position = target + offset * (1.f - t) * (1.f - t) * (1.f + 2.f * t);
            if (t >= 1.f) offset = 0;
            if (target != next)
            {
                target = next;
                offset = std::remainder(position - next, static_cast<float>(count));
                started = now;
            }
            return true;
        }
    };

    Ring pitch, effects;

    bool update(const Params& values, int event, double now)
    {
        const bool pitchMoved = pitch.update(step(event), 13, now);
        const bool effectsMoved = effects.update(glyph(values, event), 20, now);
        return pitchMoved || effectsMoved;
    }
};

inline void drawWheelPointer(juce::Graphics& g, juce::Point<float> centre, float radius)
{
    const juce::Colour cyan(0xff42e6ff);
    juce::Path pointer;
    const auto window = [&](float inner, float outer, int count) {
        const float half = juce::MathConstants<float>::pi / count;
        const auto bounds = juce::Rectangle<float>(outer * 2, outer * 2).withCentre(centre);
        pointer.addPieSegment(bounds, -half, half, inner / outer);
    };
    window(radius * .81f, radius, 20);
    window(radius * .59f, radius * .78f, 13);
    for (float width : { 10.f, 6.f, 3.f, 1.4f })
    {
        g.setColour(cyan.withAlpha(1.4f / width));
        g.strokePath(pointer, juce::PathStrokeType(width, juce::PathStrokeType::curved));
    }
    const auto top = centre.y - radius;
    g.setColour(juce::Colour(0xffd6ffff));
    juce::Path arrow;
    arrow.addTriangle(centre.x - 5, top - 2, centre.x + 5, top - 2, centre.x, top + 6);
    g.fillPath(arrow);
    g.fillRoundedRectangle(centre.x - 1.5f, centre.y - radius * .59f, 3.f, 8.f, 1.5f);
}

inline void drawWheel(juce::Graphics& g, juce::Rectangle<int> area, const Params& values, int event,
                      const WheelMotion& motion)
{
    using namespace reverbLab;
    const int cycle = 260 * duration(values);
    event %= cycle;
    const int outer = glyph(values, event);
    const auto centre = area.getCentre().toFloat();
    const auto radius = .5f * std::min(area.getWidth(), area.getHeight()) - 6.f;

    const auto ring = [&](int count, float active, float outside, float inside) {
        const float angle = juce::MathConstants<float>::twoPi / count;
        const auto bounds = juce::Rectangle<float>(2 * outside, 2 * outside).withCentre(centre);
        g.setFont(juce::FontOptions(13.f, juce::Font::bold));
        for (int i = 0; i < count; ++i)
        {
            const bool pitch = count == 13;
            const auto colour = pitch ? mint : laneColours[i % 4];
            // Both active cells meet at twelve o'clock. The rings turn in opposite directions.
            const auto position = (pitch ? active - i : i - active) * angle;
            const auto distance = std::abs(std::remainder(active - i, static_cast<float>(count)));
            const auto focus = std::max(0.f, 1.f - distance);
            const auto start = position - .5f * angle + .009f;
            const auto stop = position + .5f * angle - .009f;
            juce::Path cell, edge;
            cell.addPieSegment(bounds, start, stop, inside / outside);
            edge.addPieSegment(bounds, start, stop, 1.f - 2.f / outside);
            g.setColour(colour.withAlpha(.14f + .86f * focus));
            g.fillPath(cell);
            g.setColour(colour.withAlpha(.76f));
            g.fillPath(edge);
            g.setColour(focus > .44f ? glass : colour.brighter(.35f));
            auto label = pitch ? Helix13::parameterText(Steps + i, static_cast<float>(values[Steps + i]))
                               : juce::String(i + 1).paddedLeft('0', 2);
            // Print the numbers on the dial so their baselines follow the rim.
            const juce::Graphics::ScopedSaveState labelState(g);
            g.addTransform(juce::AffineTransform::rotation(position, centre.x, centre.y));
            const auto top = centre.translated(0.f, -.5f * (outside + inside));
            g.drawText(label, juce::Rectangle<float>(32.f, 18.f).withCentre(top), juce::Justification::centred);
        }
    };
    ring(20, motion.effects.position, radius, radius * .81f);
    ring(13, motion.pitch.position, radius * .78f, radius * .59f);
    drawWheelPointer(g, centre, radius);

    auto drawCaption = [&](const juce::String& caption, int y, float size, juce::Colour colour) {
        g.setColour(colour);
        g.setFont(juce::FontOptions(size, juce::Font::bold));
        g.drawText(caption, area.withSizeKeepingCentre(148, 24).translated(0, y), juce::Justification::centred);
    };
    drawCaption(tr("Event"), -57, 13.f, mint);
    drawCaption(juce::String(event + 1).paddedLeft('0', 3) + " / " + juce::String(cycle), -33, 22.f, juce::Colours::white);
    for (int lane = 0; lane < 4; ++lane)
    {
        const int which = effect(values, outer, lane);
        drawCaption(tr(which == 5 ? "Off" : names[lane][which]), -3 + lane * 19, 14.f, laneColours[lane]);
    }
}
}
