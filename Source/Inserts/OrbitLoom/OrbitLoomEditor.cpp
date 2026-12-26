#include "OrbitLoomPresets.h"
#include "../CreativeEditor.h"
namespace studio
{
class OrbitLoomVisual final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
  public:
    static constexpr size_t xControl = OrbitLoom::centre, yControl = OrbitLoom::depth;
    OrbitLoomVisual(OrbitLoom &p, PluginParameterDraft<OrbitLoom::Sound> &d) : processor(p), draft(d)
    {
        setWantsKeyboardFocus(true);
        setTitle(tr("Phase weave"));
        setTooltip(tr("Drag to set centre frequency and depth. Arrow keys adjust the same controls."));
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        startTimerHz(25);
    }
    ~OrbitLoomVisual() override
    {
        stopTimer();
        finish();
    }
    void timerCallback() override
    {
        const float phase = processor.currentPhase();
        if (phase != lastPhase && isShowing())
        {
            lastPhase = phase;
            repaint();
        }
    }
    float lastPhase = -1;
    void paint(juce::Graphics &g) override
    {
        const auto r = getLocalBounds().toFloat().reduced(2);
        auto field = r.reduced(32, 26);
        const float x = parameter(xControl).getValue(), y = parameter(yControl).getValue();
        const auto angle = processor.currentPhase() * juce::MathConstants<float>::twoPi;
        const auto offset = parameter(OrbitLoom::spread).getValue() * juce::MathConstants<float>::pi;
        const auto flame = juce::Colour(0xffffb871), teal = juce::Colour(0xff60f8dd);
        juce::ColourGradient bg(juce::Colour(0xff1d2c42), field.getCentre(), juce::Colour(0xff080d1b), r.getTopRight(),
                                true);
        g.setGradientFill(bg);
        g.fillRoundedRectangle(r, 10);
        g.setColour(juce::Colour(0xff344054));
        g.drawRoundedRectangle(r, 10, 1.f);
        if (hasKeyboardFocus(false))
        {
            g.setColour(teal);
            g.drawRoundedRectangle(r.reduced(3), 8, 1.f);
        }
        const auto cursor =
            juce::Point<float>(field.getX() + x * field.getWidth(), field.getBottom() - y * field.getHeight());
        g.setColour(juce::Colour(0xffb8dcea).withAlpha(.12f));
        for (int i = 0; i <= 40; ++i)
        {
            auto a = field.getX() + i * field.getWidth() / 40.f;
            for (int j = 0; j <= 12; ++j)
                g.fillEllipse(a - .8f, field.getY() + j * field.getHeight() / 12.f - .8f, 1.6f, 1.6f);
        }
        // Two banks of silk threads share the phase of the actual stereo all-pass sweeps.
        for (int side = 0; side < 2; ++side)
        {
            const auto tint = side == 0 ? teal : flame;
            const float phi = angle + side * offset;
            for (int thread = 0; thread < 26; ++thread)
            {
                const float v = thread / 25.f - .5f;
                juce::Path strand;
                for (int i = 0; i <= 220; ++i)
                {
                    const float t = i / 220.f;
                    const float a = t * juce::MathConstants<float>::twoPi;
                    const float bow = std::sin(a * .5f);
                    const float weave = std::sin(a * (1.25f + 1.5f * x) + phi + v * 3.4f) * (.15f + .56f * y) +
                                        .22f * std::sin(3.f * a - phi + v);
                    const float h = (side == 0 ? 1.f : -1.f) * (.78f * v * (1.f - bow) + weave * bow);
                    const auto pt = juce::Point<float>(field.getX() + t * field.getWidth(),
                                                       field.getCentreY() + h * field.getHeight() * .47f);
                    if (i == 0)
                        strand.startNewSubPath(pt);
                    else
                        strand.lineTo(pt);
                    if (i == static_cast<int>(std::fmod(.5f + .47f * std::sin(phi + v), 1.f) * 220))
                    {
                        g.setColour(tint.withAlpha(.80f));
                        g.fillEllipse(pt.x - 1.55f, pt.y - 1.55f, 3.1f, 3.1f);
                    }
                }
                g.setColour(tint.withAlpha(.025f));
                g.strokePath(strand, juce::PathStrokeType(5.f));
                g.setColour(tint.withAlpha(.58f - .65f * std::abs(v)));
                g.strokePath(strand, juce::PathStrokeType(.95f));
            }
        }
        g.setColour(juce::Colours::white.withAlpha(.19f));
        g.drawVerticalLine(juce::roundToInt(cursor.x), field.getY(), field.getBottom());
        g.drawHorizontalLine(juce::roundToInt(cursor.y), field.getX(), field.getRight());
        g.setColour(juce::Colours::white);
        g.drawEllipse(cursor.x - 9, cursor.y - 9, 18, 18, 1.4f);
        g.fillEllipse(cursor.x - 3, cursor.y - 3, 6, 6);
        g.setFont(juce::FontOptions(12.f, juce::Font::bold));
        g.setColour(teal);
        g.drawFittedText(tr("DEPTH"), r.toNearestInt().reduced(14, 8).removeFromTop(16),
                         juce::Justification::centredLeft, 1);
        g.setColour(flame);
        g.drawFittedText(tr("CENTRE"), r.toNearestInt().reduced(14, 8).removeFromBottom(16),
                         juce::Justification::centredRight, 1);
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        if (!e.mods.isLeftButtonDown() || dragging)
            return;
        grabKeyboardFocus();
        parameter(xControl).beginChangeGesture();
        parameter(yControl).beginChangeGesture();
        dragging = true;
        edit(e.position);
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (dragging)
            edit(e.position);
    }
    void mouseUp(const juce::MouseEvent &e) override
    {
        if (dragging)
        {
            edit(e.position);
            finish();
        }
    }
    bool keyPressed(const juce::KeyPress &k) override
    {
        int c = k.getKeyCode();
        bool horizontal = c == juce::KeyPress::leftKey || c == juce::KeyPress::rightKey;
        if (!horizontal && c != juce::KeyPress::upKey && c != juce::KeyPress::downKey)
            return false;
        auto &p = parameter(horizontal ? xControl : yControl);
        float direction = (c == juce::KeyPress::leftKey || c == juce::KeyPress::downKey) ? -1.f : 1.f;
        p.beginChangeGesture();
        p.setValueNotifyingHost(
            juce::jlimit(0.f, 1.f, p.getValue() + direction * (k.getModifiers().isShiftDown() ? .1f : .01f)));
        p.endChangeGesture();
        repaint();
        return true;
    }

  private:
    juce::RangedAudioParameter &parameter(size_t i) const
    {
        return draft.parameter(processor.control(static_cast<int>(i)));
    }
    void edit(juce::Point<float> p)
    {
        auto f = getLocalBounds().toFloat().reduced(2).reduced(32, 26);
        if (f.isEmpty())
            return;
        parameter(xControl).setValueNotifyingHost(juce::jlimit(0.f, 1.f, (p.x - f.getX()) / f.getWidth()));
        parameter(yControl).setValueNotifyingHost(juce::jlimit(0.f, 1.f, (f.getBottom() - p.y) / f.getHeight()));
        repaint();
    }
    void finish()
    {
        if (dragging)
        {
            parameter(yControl).endChangeGesture();
            parameter(xControl).endChangeGesture();
            dragging = false;
        }
    }
    OrbitLoom &processor;
    PluginParameterDraft<OrbitLoom::Sound> &draft;
    bool dragging = false;
};
juce::AudioProcessorEditor *OrbitLoom::createEditor()
{
    return new CreativeEditor<OrbitLoom, OrbitLoomVisual>(*this, "Orbit Loom", "Weave motion through six phase stages",
                                                          "Orbit Loom presets", orbitLoom::factory, orbitLoom::groups);
}
} // namespace studio
