#pragma once

#include "AdvancedSettingsButton.h"
#include "EffectEditor.h"

namespace studio
{
// Both controls refer to the editor draft and express their times in milliseconds.
class DetectorTimingPanel final : public juce::Component
{
    using Layout = instrumentPanel::SpaceControls;
    static constexpr int pad = Layout::padding;

public:
    DetectorTimingPanel(juce::RangedAudioParameter& attack, juce::RangedAudioParameter& release,
                        juce::String heading, std::shared_ptr<void> draftOwner = {})
        : lifetime(std::move(draftOwner))
    {
        setTitle(heading);
        setComponentID("detector-timing");
        const std::array params {&attack, &release};
        for (size_t i = 0; i < params.size(); ++i)
        {
            auto& dial = dials[i];
            instrumentPanel::styleHardwareDial(dial, labels[i], look, *params[i]);
            dial.setComponentID(i ? "detector-release" : "detector-attack");
            dial.setScrollWheelEnabled(false);
            dial.onValueChange = [this] { repaint(); };
            addAndMakeVisible(dial);
            addAndMakeVisible(labels[i]);
            links[i] = std::make_unique<juce::SliderParameterAttachment>(*params[i], dial, nullptr);
        }
    }

    ~DetectorTimingPanel() override
    {
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }

    juce::Rectangle<int> screenBounds() const
    {
        return getLocalBounds().withTrimmedBottom(Layout::dialSize + Layout::labelHeight + 3 * pad + 20);
    }

    void resized() override
    {
        auto rack = getLocalBounds().withTrimmedTop(screenBounds().getBottom() + pad - Layout::dialTop);
        Layout::placeDials(rack, dials, labels);
    }

    void paint(juce::Graphics& g) override
    {
        auto frame = screenBounds().toFloat();
        reverbLab::screen(g, frame);
        auto plot = frame.reduced(reverbLab::screenGlassInset + pad);
        g.setColour(reverbLab::amber);
        g.setFont(juce::FontOptions(14.f, juce::Font::bold));
        g.drawFittedText(getTitle(), plot.removeFromTop(22).toNearestInt().withTrimmedLeft(
            juce::roundToInt(plot.getWidth() * .5f)), juce::Justification::centredRight, 1);
        plot.removeFromTop(pad);
        auto axis = plot.removeFromBottom(22.f);
        if (plot.isEmpty()) return;

        // One rectangular test pulse, with the same one-pole response as the audio detector.
        const double attack = std::max(.01, dials[0].getValue());
        const double release = std::max(.01, dials[1].getValue());
        constexpr double pulse = 160.;
        const double span = std::max(500., pulse + 3. * release);
        const auto peak = -std::expm1(-pulse / attack);
        g.setFont(juce::FontOptions(12.f));
        for (int tick = 0; tick <= 4; ++tick)
        {
            const auto x = plot.getX() + plot.getWidth() * tick / 4.f;
            g.setColour(reverbLab::mint.withAlpha(.2f));
            g.drawLine(x, plot.getY(), x, plot.getBottom());
            const auto label = axis.withSizeKeepingCentre(72.f, axis.getHeight())
                                   .withCentre({x, axis.getCentreY()}).constrainedWithin(axis);
            g.setColour(reverbLab::mint.withAlpha(.85f));
            g.drawText(juce::String(juce::roundToInt(span * tick / 4.)) + " ms", label,
                       tick == 0 ? juce::Justification::centredLeft : tick == 4
                       ? juce::Justification::centredRight : juce::Justification::centred);
        }
        const auto edge = plot.getX() + plot.getWidth() * static_cast<float>(pulse / span);
        g.setColour(reverbLab::amber.withAlpha(.16f));
        g.fillRect(plot.withRight(edge));
        g.setColour(reverbLab::amber);
        g.drawLine(plot.getX(), plot.getY(), edge, plot.getY(), 1.5f);
        g.drawLine(edge, plot.getY(), edge, plot.getBottom(), 1.5f);
        juce::Path curve;
        curve.startNewSubPath(plot.getX(), plot.getBottom());
        for (int x = 1; x <= static_cast<int>(plot.getWidth()); ++x)
        {
            const auto t = span * x / plot.getWidth();
            const auto y = t < pulse ? -std::expm1(-t / attack) : peak * std::exp((pulse - t) / release);
            curve.lineTo(plot.getX() + x, plot.getBottom() - plot.getHeight() * static_cast<float>(y));
        }
        g.setColour(reverbLab::mint);
        g.strokePath(curve, juce::PathStrokeType(2.f));
        g.setFont(juce::FontOptions(14.f));
        g.setColour(reverbLab::ink);
        for (size_t i = 0; i < labels.size(); ++i)
        {
            const auto& label = labels[i];
            g.drawText(juce::String(dials[i].getValue(), 1) + " ms",
                       label.getBounds().withY(label.getBottom() + pad).withHeight(20), juce::Justification::centred);
        }
    }

    static void install(EffectEditor& editor, PluginGraph& graph, std::shared_ptr<DetectorTimingPanel> panel)
    {
        auto* page = graph.findParentComponentOfClass<SettingsPage>();
        if (!page) return;
        auto* preset = dynamic_cast<instrumentPanel::PresetName*>(page->findChildWithID("effect-current-preset"));
        juce::Viewport* strip = nullptr;
        for (auto* child : page->getChildren())
            if (auto* view = dynamic_cast<juce::Viewport*>(child)) strip = view;
        jassert(strip && preset);
        if (!strip || !preset) return;
        page->addChildComponent(*panel);
        preset->toFront(false);
        page->layout = [quick = std::move(page->layout), panel, preset](juce::Rectangle<int> area) {
            if (!panel->isVisible()) return quick(area);
            panel->setBounds(area);
            preset->placeOnScreen(panel->screenBounds().translated(panel->getX(), panel->getY()).toFloat());
        };
        auto button = std::make_unique<AdvancedSettingsButton>();
        button->onPageChange = [page, panel, &graph, strip](bool advanced) {
            graph.setVisible(!advanced);
            strip->setVisible(!advanced);
            panel->setVisible(advanced);
            page->resized();
        };
        editor.addHeaderAction(std::move(button));
    }

private:
    std::shared_ptr<void> lifetime;
    reverbLab::HardwareLook look;
    std::array<ValueHintSlider, 2> dials;
    std::array<juce::Label, 2> labels;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 2> links;
};
}
