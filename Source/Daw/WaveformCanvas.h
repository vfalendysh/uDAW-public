#pragma once

#include "WaveformEdit.h"
#include "../Shared/Ui/SettingsPanel.h"

namespace studio
{
class WaveformGlyph final : public juce::Button
{
public:
    enum class Symbol
    {
        gain, normalise, fadeIn, fadeOut, silence, compress, smooth, pencil, reverse, stretch,
        pitch, cut, nudge, repeat, crossfade, undo, redo, compare, fit, zoomSelection, selectAll, add, count
    };

    WaveformGlyph() : juce::Button({}) { setWantsKeyboardFocus(true); }

    void configure(Symbol value, const char* title, const char* id)
    {
        symbol = value;
        setComponentID(id);
        setUiTitle(*this, title);
        setUiTooltip(*this, title);
    }

    void paintButton(juce::Graphics& g, bool hover, bool pressed) override
    {
        auto fill = getToggleState() ? interfaceColours.active : panel.brighter(0.18f);
        if (hover || pressed) fill = fill.brighter(pressed ? 0.30f : 0.15f);
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(fill);
        g.fillRoundedRectangle(bounds, 4);
        g.setColour(studio::text.withAlpha(isEnabled() ? 1.0f : 0.38f));
        const auto centre = bounds.getCentre();
        g.addTransform(juce::AffineTransform::translation(centre.x, centre.y));
        const auto line = [&](float x, float y, float endX, float endY) { g.drawLine(x, y, endX, endY, 1.3f); };
        const auto box = [&](float x, float y, float width, float height) {
            g.drawRoundedRectangle(x, y, width, height, 0.7f, 1.2f);
        };
        const auto arrow = [&](float x, float y, float toX, float toY) {
            line(x, y, toX, toY);
            const auto dx = toX - x, dy = toY - y;
            const auto length = std::hypot(dx, dy);
            const auto ux = dx / length, uy = dy / length;
            line(toX, toY, toX - 3 * ux + 2.2f * uy, toY - 3 * uy - 2.2f * ux);
            line(toX, toY, toX - 3 * ux - 2.2f * uy, toY - 3 * uy + 2.2f * ux);
        };
        const auto curve = [&](std::initializer_list<juce::Point<float>> points) {
            juce::Path path;
            path.startNewSubPath(*points.begin());
            for (auto point = std::next(points.begin()); point != points.end(); ++point) path.lineTo(*point);
            g.strokePath(path, juce::PathStrokeType(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };

        switch (symbol)
        {
            case Symbol::gain:
                line(-6, 3, 6, 3); line(-2, 0, -2, 6); line(2, -3, 7, -3); line(4.5f, -5.5f, 4.5f, -0.5f); break;
            case Symbol::normalise:
                line(-6, -5, 6, -5); curve({{-7, 4}, {-4, 1}, {-2, 4}, {1, -3}, {4, 3}, {7, 1}}); break;
            case Symbol::fadeIn:
                curve({{-6, 5}, {-1, 4}, {2, 1}, {6, -5}}); line(-6, 6, 6, 6); break;
            case Symbol::fadeOut:
                curve({{-6, -5}, {-2, 1}, {1, 4}, {6, 5}}); line(-6, 6, 6, 6); break;
            case Symbol::silence:
                line(-7, 0, 7, 0); line(-7, -4, -7, 4); line(7, -4, 7, 4); break;
            case Symbol::compress:
                curve({{-6, 6}, {0, 0}, {6, -2}}); arrow(3, -6, 3, -2.5f); break;
            case Symbol::smooth:
            {
                juce::Path path;
                path.startNewSubPath(-7, 2); path.cubicTo(-3, 2, -4, -5, 0, -4);
                path.cubicTo(4, -4, 4, 4, 7, 2);
                g.strokePath(path, juce::PathStrokeType(1.35f)); break;
            }
            case Symbol::pencil:
                curve({{-6, 6}, {-4, 1}, {4, -7}, {7, -4}, {-1, 4}, {-6, 6}}); line(2, -5, 5, -2); break;
            case Symbol::reverse:
                arrow(6, -3, -6, -3); arrow(-6, 3, 6, 3); break;
            case Symbol::stretch:
                arrow(-1, 0, -7, 0); arrow(1, 0, 7, 0); line(0, -5, 0, 5); break;
            case Symbol::pitch:
                g.fillEllipse(-6, 1, 4, 3); line(-2, 2, -2, -5); line(-2, -5, 2, -3); arrow(5, 5, 5, -4); break;
            case Symbol::cut:
                g.drawEllipse(-7, 2, 4, 4, 1.2f); g.drawEllipse(3, 2, 4, 4, 1.2f);
                line(-3.5f, 2.5f, 4, -6); line(3.5f, 2.5f, -4, -6); break;
            case Symbol::nudge:
                box(-7, -4, 5, 8); arrow(0, 0, 7, 0); break;
            case Symbol::repeat:
                curve({{-6, 1}, {-6, -4}, {4, -4}}); arrow(2, -4, 7, -4);
                curve({{6, -1}, {6, 4}, {-4, 4}}); arrow(-2, 4, -7, 4); break;
            case Symbol::crossfade:
                line(-7, 5, 7, -5); line(-7, -5, 7, 5); break;
            case Symbol::undo: case Symbol::redo:
            {
                const auto d = symbol == Symbol::undo ? 1.0f : -1.0f;
                curve({{5*d, 5}, {6*d, 1}, {4*d, -2}, {-5*d, -2}});
                arrow(-1*d, -2, -6*d, -2); break;
            }
            case Symbol::compare:
                box(-7, -5, 14, 10); line(0, -5, 0, 5); g.fillRect(-6.0f, -4.0f, 5.0f, 8.0f); break;
            case Symbol::fit:
                line(-7, -5, -7, 5); line(7, -5, 7, 5); arrow(-1, 0, -6, 0); arrow(1, 0, 6, 0); break;
            case Symbol::zoomSelection:
                box(-7, -5, 14, 10); box(-3, -3, 6, 6); break;
            case Symbol::selectAll:
                curve({{-3, -5}, {-7, -5}, {-7, 5}, {-3, 5}}); curve({{3, -5}, {7, -5}, {7, 5}, {3, 5}});
                line(-3, 0, 3, 0); break;
            case Symbol::add:
                curve({{-6, 0}, {-2, 4}, {6, -5}}); break;
            default: break;
        }
        if (hasKeyboardFocus(false))
        {
            g.setColour(accent);
            g.drawRoundedRectangle(bounds.translated(-centre.x, -centre.y).reduced(0.5f), 4, 1.2f);
        }
    }

private:
    Symbol symbol = Symbol::gain;
};

class WaveformCanvas final : public juce::Component
{
public:
    std::function<void(juce::Range<int>, int)> selected;
    std::function<void(int, int)> zoomAt;
    std::function<void(int)> scrollBy;
    std::function<void(std::map<int, float>, int)> drawSamples;

    WaveformCanvas()
    {
        setComponentID("wave-editor-canvas");
        setTitle("Audio waveform");
        setWantsKeyboardFocus(true);
    }

    void update(const WaveDraft& waveform, juce::Range<int> visible, juce::Range<int> selection,
                int cursor, bool original, bool pencilTool)
    {
        draft = &waveform;
        view = visible;
        chosen = selection;
        position = cursor;
        dry = original;
        pencil = pencilTool;
        setMouseCursor(pencil ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::IBeamCursor);
        repaint();
    }

    int plotWidth() const { return plot().getWidth(); }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.setColour(background.darker(0.13f));
        g.fillRoundedRectangle(bounds.reduced(0.5f), 5);
        g.setColour(grid);
        g.drawRoundedRectangle(bounds.reduced(0.5f), 5, 1);
        if (!draft || view.isEmpty() || plotWidth() < 20) return;

        const auto audio = plot();
        const auto bySample = view.getLength() * 2 <= plotWidth();
        const auto ink = dry ? secondary : accent;
        const auto xAt = [&](int sample) { return xFor(sample); };
        auto highlighted = chosen.getIntersectionWith(view);
        if (!highlighted.isEmpty())
        {
            g.setColour(accent.withAlpha(dry ? 0.12f : 0.17f));
            g.fillRect(juce::Rectangle<float>{xAt(highlighted.getStart()), static_cast<float>(audio.getY()),
                std::max(1.0f, xAt(highlighted.getEnd()) - xAt(highlighted.getStart())), static_cast<float>(audio.getHeight())});
        }

        const auto tick = chooseTick(bySample ? std::max(1.0, view.getLength() * 0.18) : view.getLength() / (6.0 * draft->rate));
        const auto rulerUnit = bySample ? 1.0 : draft->rate;
        g.setFont(juce::FontOptions(11.0f));
        for (auto frame = std::ceil(view.getStart() / (tick * rulerUnit)) * tick * rulerUnit;
             frame < view.getEnd(); frame += tick * rulerUnit)
        {
            const auto x = xAt(juce::roundToInt(frame));
            g.setColour(grid.withAlpha(0.75f));
            g.drawVerticalLine(juce::roundToInt(x), static_cast<float>(audio.getY() - 3), static_cast<float>(audio.getBottom()));
            g.setColour(secondary);
            const auto label = bySample ? juce::String(juce::roundToInt(frame)) : juce::String(frame / draft->rate, tick >= 0.1 ? 2 : 3);
            g.drawText(label, juce::Rectangle<float>{x + 3, 2, 65, 17}, juce::Justification::centredLeft);
        }

        juce::Graphics::ScopedSaveState scoped(g);
        g.reduceClipRegion(audio.expanded(1, 0));
        for (int channel = 0; channel < draft->channels; ++channel)
        {
            const auto row = channelBounds(channel);
            const auto mid = row.getCentreY();
            const auto height = row.getHeight() * 0.44f;
            const auto yAt = [mid, height](float v) { return mid - std::clamp(v, -1.0f, 1.0f) * height; };
            g.setColour(grid.brighter(0.16f));
            g.drawHorizontalLine(juce::roundToInt(mid), row.getX(), row.getRight());
            if (channel > 0) g.drawHorizontalLine(juce::roundToInt(row.getY()), row.getX(), row.getRight());
            g.setColour(ink);
            if (bySample)
            {
                float previousX = xAt(view.getStart()), previousY = yAt(draft->sample(channel, view.getStart()));
                for (int frame = view.getStart(); frame < view.getEnd(); ++frame)
                {
                    const auto found = channel == pencilChannel ? stroke.find(frame) : stroke.end();
                    const auto x = xAt(frame);
                    const auto y = yAt(found == stroke.end() ? draft->sample(channel, frame) : found->second);
                    if (frame > view.getStart()) g.drawLine(previousX, previousY, x, y, 1.15f);
                    g.fillEllipse(x - 1.7f, y - 1.7f, 3.4f, 3.4f);
                    previousX = x;
                    previousY = y;
                }
            }
            else
            {
                const auto step = static_cast<double>(view.getLength()) / audio.getWidth();
                for (int x = 0; x < audio.getWidth(); ++x)
                {
                    const auto start = view.getStart() + static_cast<int>(x * step);
                    const auto end = std::min(view.getEnd(), view.getStart() + static_cast<int>(std::ceil((x + 1) * step)));
                    const auto values = draft->extrema(channel, start, end);
                    g.drawVerticalLine(audio.getX() + x, yAt(values.getEnd()), std::max(yAt(values.getEnd()) + 0.8f, yAt(values.getStart())));
                }
            }
        }
        if (view.contains(position))
        {
            g.setColour(text.withAlpha(0.85f));
            g.drawVerticalLine(juce::roundToInt(xAt(position)), static_cast<float>(audio.getY()), static_cast<float>(audio.getBottom()));
        }
        g.setColour(secondary);
        if (draft->channels == 2)
            for (int channel = 0; channel < 2; ++channel)
                g.drawText(channel == 0 ? "L" : "R", channelBounds(channel).toNearestInt().reduced(7, 5), juce::Justification::topLeft);
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (!draft || !event.mods.isLeftButtonDown() || !plot().contains(event.getPosition())) return;
        grabKeyboardFocus();
        auto sample = frameAt(event.position.x);
        if (pencil && !dry)
        {
            if (view.getLength() * 2 > plotWidth())
            {
                if (zoomAt) zoomAt(sample, 0);
                return;
            }
            pencilChannel = draft->channels == 2 && event.position.y >= channelBounds(0).getBottom() ? 1 : 0;
            stroke.clear();
            writePoint(event.position);
            return;
        }
        anchor = sample;
        if (selected) selected({}, sample);
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (!draft) return;
        if (pencilChannel >= 0)
        {
            writePoint(event.position);
            return;
        }
        if (anchor >= 0 && selected)
        {
            const auto at = frameAt(event.position.x);
            selected({std::min(anchor, at), std::min(draft->frames(), std::max(anchor, at) + 1)}, at);
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        anchor = -1;
        if (pencilChannel < 0) return;
        const auto channel = std::exchange(pencilChannel, -1);
        auto points = std::exchange(stroke, {});
        if (drawSamples && !points.empty()) drawSamples(std::move(points), channel);
        repaint();
    }

    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        if (event.mods.isCtrlDown() && zoomAt)
            zoomAt(frameAt(event.position.x), wheel.deltaY >= 0 ? 1 : -1);
        else if (scrollBy)
        {
            const auto amount = std::abs(wheel.deltaX) > 0 ? wheel.deltaX : -wheel.deltaY;
            scrollBy(juce::roundToInt(view.getLength() * amount * 0.5));
        }
    }

private:
    static double chooseTick(double wanted)
    {
        if (wanted <= 0) return 1;
        const auto power = std::pow(10.0, std::floor(std::log10(wanted)));
        const auto step = wanted / power;
        return power * (step <= 1.0 ? 1.0 : step <= 2.0 ? 2.0 : step <= 5.0 ? 5.0 : 10.0);
    }

    juce::Rectangle<int> plot() const { return getLocalBounds().reduced(8, 6).withTrimmedTop(15); }
    juce::Rectangle<float> channelBounds(int channel) const
    {
        const auto area = plot().toFloat();
        const auto height = area.getHeight() / (draft ? draft->channels : 1);
        return area.withY(area.getY() + height * channel).withHeight(height);
    }
    float xFor(int sample) const
    {
        return plot().getX() + static_cast<float>(sample - view.getStart()) * plotWidth() / view.getLength();
    }
    int frameAt(float x) const
    {
        if (!draft || plotWidth() <= 0 || draft->frames() <= 0) return 0;
        return std::clamp(view.getStart() + juce::roundToInt((x - plot().getX()) * view.getLength() / plotWidth()),
                          0, draft->frames() - 1);
    }
    void writePoint(juce::Point<float> point)
    {
        const auto row = channelBounds(pencilChannel);
        if (row.getHeight() <= 0) return;
        stroke[frameAt(point.x)] = std::clamp((row.getCentreY() - point.y) / (row.getHeight() * 0.44f), -1.0f, 1.0f);
        repaint();
    }

    const WaveDraft* draft = nullptr;
    juce::Range<int> view, chosen;
    std::map<int, float> stroke;
    int position = 0, anchor = -1, pencilChannel = -1;
    bool dry = false, pencil = false;
};
}
