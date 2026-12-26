#include "GlassCometPresets.h"
#include "../CreativeEditor.h"

namespace studio
{
namespace
{
class CometField final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    static constexpr auto xControl = GlassComet::time;
    static constexpr auto yControl = GlassComet::fracture;

    CometField(GlassComet& processor, PluginParameterDraft<GlassComet::Sound>& parameters)
        : effect(processor), draft(parameters)
    {
        setTitle(tr("Spectral echo paths"));
        setTooltip(tr("Drag to change time and fracture. Arrow keys adjust the same controls."));
        setWantsKeyboardFocus(true);
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        startTimerHz(30);
    }

    ~CometField() override
    {
        stopTimer();
        endGesture();
    }

    void paint(juce::Graphics& g) override
    {
        const auto frame = getLocalBounds().toFloat();
        reverbLab::screen(g, frame);
        const auto field = graph();
        if (field.isEmpty()) return;

        auto& time = parameter(xControl);
        const float position = time.convertFrom0to1(time.getValue()) / axisMilliseconds;
        const auto spread = unit(yControl);
        const auto decay = unit(GlassComet::feedback);
        const auto energy = effect.activity();
        const auto extent = field.getWidth();
        const auto centre = field.getCentreY();
        const auto origin = juce::Point<float>{field.getX(), centre};
        const std::array colours {juce::Colour(0xfff2b883), juce::Colour(0xff74ead6), juce::Colour(0xffb8a4ff)};
        const std::array<float, 3> lanes {1.f, 0.f, -1.f};
        const juce::Graphics::ScopedSaveState viewport(g);
        g.reduceClipRegion(frame.toNearestInt().reduced(2));

        // The scale spans the 1.4 second maximum. Each first marker marks its first arrival.
        g.setColour(juce::Colour(0xff24434d));
        g.setFont(juce::FontOptions(11.f));
        for (int mark = 0; mark <= divisions; ++mark)
        {
            const auto x = field.getX() + extent * static_cast<float>(mark) / divisions;
            g.drawVerticalLine(juce::roundToInt(x), field.getY(), field.getBottom());
            g.setColour(juce::Colour(0xff9bafb9));
            g.drawText(juce::String(mark * tickMilliseconds), juce::Rectangle<float>{x - 22, field.getBottom() + 4, 44, 16},
                       juce::Justification::centred);
            g.setColour(juce::Colour(0xff24434d));
        }
        g.drawHorizontalLine(juce::roundToInt(centre), field.getX(), field.getRight());

        for (size_t band = 0; band < colours.size(); ++band)
        {
            const auto y = centre + lanes[band] * (23.f + spread * 71.f);
            const auto arrival = position * GlassComet::ratio(band, spread);
            const auto first = juce::Point<float> {origin.x + arrival * extent, y};
            const auto colour = colours[band];
            const auto light = std::sqrt(std::min(1.f, energy[band] * 3.f));
            juce::Path wake;
            wake.startNewSubPath(origin);
            wake.cubicTo(origin.translated(arrival * extent * .66f, 0),
                         first.translated(-arrival * extent * .2f, 0), first);
            wake.lineTo(field.getRight(), y);
            g.setColour(colour.withAlpha(.09f + light * .22f));
            g.strokePath(wake, juce::PathStrokeType(9.f));
            g.setColour(colour.withAlpha(.53f + light * .44f));
            g.strokePath(wake, juce::PathStrokeType(1.4f));
            float strength = 1.f;
            for (float repeat = arrival; repeat <= 1.f && strength > .05f; repeat += arrival)
            {
                const auto x = field.getX() + repeat * extent;
                const auto r = 3.f + 7.f * strength + light * 4.f * strength;
                juce::Path shard;
                shard.startNewSubPath(x - r * 2.3f, y);
                shard.lineTo(x + r * .35f, y - r * .7f);
                shard.lineTo(x + r, y);
                shard.lineTo(x + r * .35f, y + r * .8f);
                shard.closeSubPath();
                g.setColour(colour.withAlpha(.27f + strength * .66f));
                g.fillPath(shard);
                strength *= decay * .74f;
            }
        }

        const auto handle = juce::Point<float>{field.getX() + extent * position, field.getBottom() - field.getHeight() * spread};
        constexpr float radius = 7.f;
        g.setColour(reverbLab::amber.withAlpha(.55f));
        g.drawLine(handle.x - 14.f, handle.y, handle.x + 14.f, handle.y);
        g.drawLine(handle.x, handle.y - 14.f, handle.x, handle.y + 14.f);
        g.setColour(reverbLab::amber);
        g.drawEllipse(handle.x - radius, handle.y - radius, radius * 2, radius * 2, 1.7f);

        g.setFont(juce::FontOptions(12.f, juce::Font::bold));
        const std::array labels {tr("LOW"), tr("MID"), tr("HIGH")};
        for (size_t b = 0; b < colours.size(); ++b)
        {
            const auto x = field.getX() + 83.f * static_cast<float>(b);
            g.setColour(colours[b]);
            g.fillEllipse(x, 19.f, 6.f, 6.f);
            g.drawText(labels[b], juce::Rectangle<float>{x + 13.f, 14.f, 66.f, 16.f}, juce::Justification::centredLeft);
        }
        g.setColour(juce::Colour(0xffa7b8c2));
        g.drawText(tr("TIME (MS)"), juce::Rectangle<float>{field.getRight() - 110.f, 14.f, 110.f, 16.f},
                   juce::Justification::centredRight);
        if (hasKeyboardFocus(false))
        {
            g.setColour(reverbLab::amber.withAlpha(.75f));
            g.drawRoundedRectangle(frame.reduced(2.f), 9.f, 1.4f);
        }
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (dragging || !event.mods.isLeftButtonDown() || !graph().contains(event.position)) return;
        if (getPeer()) grabKeyboardFocus();
        parameter(xControl).beginChangeGesture();
        parameter(yControl).beginChangeGesture();
        dragging = true;
        edit(event.position);
    }

    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (dragging) edit(event.position);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (!dragging) return;
        edit(event.position);
        endGesture();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto code = key.getKeyCode();
        const bool horizontal = code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey;
        if (!horizontal && code != juce::KeyPress::upKey && code != juce::KeyPress::downKey) return false;
        auto& p = parameter(horizontal ? xControl : yControl);
        const auto step = key.getModifiers().isShiftDown() ? .1f : .01f;
        const auto sign = code == juce::KeyPress::leftKey || code == juce::KeyPress::downKey ? -1.f : 1.f;
        p.beginChangeGesture();
        p.setValueNotifyingHost(std::clamp(p.getValue() + sign * step, 0.f, 1.f));
        p.endChangeGesture();
        repaint();
        return true;
    }

private:
    // The scale includes the late low-band echo beyond the Time knob's maximum.
    static constexpr int divisions = 7, tickMilliseconds = 200;
    static constexpr float axisMilliseconds = divisions * tickMilliseconds;

    juce::Rectangle<float> graph() const
    {
        return getLocalBounds().toFloat().reduced(36.f, 42.f);
    }

    juce::RangedAudioParameter& parameter(size_t id)
    {
        return draft.parameter(effect.control(id));
    }

    float unit(size_t id) { return parameter(id).getValue(); }

    void edit(juce::Point<float> point)
    {
        const auto field = graph();
        if (field.isEmpty()) return;
        auto& time = parameter(xControl);
        const auto ms = axisMilliseconds * (point.x - field.getX()) / field.getWidth();
        time.setValueNotifyingHost(time.convertTo0to1(time.getNormalisableRange().snapToLegalValue(ms)));
        parameter(yControl).setValueNotifyingHost(std::clamp((field.getBottom() - point.y) / field.getHeight(), 0.f, 1.f));
        repaint();
    }

    void endGesture()
    {
        if (!dragging) return;
        dragging = false;
        parameter(yControl).endChangeGesture();
        parameter(xControl).endChangeGesture();
    }

    void timerCallback() override
    {
        if (!isShowing()) return;
        auto meters = effect.activity();
        if (meters != previousMeters)
        {
            previousMeters = meters;
            repaint();
        }
    }

    std::array<float, 3> previousMeters {};

    GlassComet& effect;
    PluginParameterDraft<GlassComet::Sound>& draft;
    bool dragging = false;
};
}

juce::AudioProcessorEditor* GlassComet::createEditor()
{
    return new CreativeEditor<GlassComet, CometField>(*this, "Glass Comet", "Spectral echo",
        "Glass Comet presets", glassComet::factory, glassComet::groups);
}
}
