#pragma once

#include "Helix13.h"

namespace studio::helix13
{
// A second faceplate within the same SettingsPage. Bind directly to the
// editor's draft so switching views has no effect on the audition.
class AdvancedPanel final : public juce::Component
{
public:
    explicit AdvancedPanel(auto&& parameter)
    {
        setComponentID("helix-advanced");
        for (size_t i = 0; i < menus.size(); ++i)
        {
            const auto id = menuIds[i];
            auto& control = parameter(id);
            juce::StringArray items;
            for (int k = 0; k <= quant(id); ++k)
                items.add(Helix13::parameterText(id, static_cast<float>(k) / quant(id)));
            menus[i].setComponentID(control.paramID);
            menus[i].setOnGlass(true);
            menus[i].bind(control, items, Helix13::parameterName(id));
            addAndMakeVisible(menus[i]);
        }
        for (size_t i = 0; i < dials.size(); ++i)
        {
            auto& control = parameter(dialIds[i]);
            instrumentPanel::styleHardwareDial(dials[i], labels[i], look, control);
            dials[i].setComponentID(control.paramID);
            dials[i].setWantsKeyboardFocus(true);
            dials[i].setTooltip(control.getName(128));
            dials[i].setScrollWheelEnabled(false);
            addAndMakeVisible(dials[i]);
            addAndMakeVisible(labels[i]);
            bindings[i] = std::make_unique<juce::SliderParameterAttachment>(control, dials[i], nullptr);
        }
    }

    ~AdvancedPanel() override
    {
        for (auto& dial : dials) dial.setLookAndFeel(nullptr);
    }

    void update(const Params& parameters, const juce::String& name)
    {
        sound = parameters;
        preset = name;
        repaint(screen);
    }

    void resized() override
    {
        using Layout = instrumentPanel::SpaceControls;
        screen = getLocalBounds();
        auto rack = screen.removeFromBottom(Layout::dialSize + Layout::labelHeight);
        screen.removeFromBottom(gap);
        auto glass = screen.reduced(reverbLab::screenGlassInset + gap);
        title = glass.removeFromTop(22);
        glass.removeFromTop(gap);
        const auto width = (glass.getWidth() - 3 * gap) / 2;
        for (size_t i = 0; i < menus.size(); ++i)
        {
            auto column = glass.removeFromLeft(width);
            glass.removeFromLeft(3 * gap);
            auto row = column.removeFromTop(28);
            menus[i].setBounds(row.removeFromRight(164));
            headings[i] = row.withTrimmedRight(gap);
            column.removeFromTop(gap);
            column.removeFromBottom(28 + gap);
            plots[i] = column;
        }
        for (size_t i = 0; i < dials.size(); ++i)
        {
            auto cell = rack.removeFromLeft(rack.getWidth() / static_cast<int>(dials.size() - i));
            readouts[i] = cell.withY(screen.getBottom() - reverbLab::screenGlassInset - gap - 28).withHeight(28);
            dials[i].setBounds(cell.removeFromTop(Layout::dialSize).withSizeKeepingCentre(Layout::dialSize, Layout::dialSize));
            labels[i].setBounds(cell);
        }
    }

    void paint(juce::Graphics& g) override
    {
        reverbLab::screen(g, screen.toFloat());
        g.setColour(reverbLab::mint);
        g.setFont(juce::FontOptions(17.f, juce::Font::bold));
        auto heading = title;
        const auto left = heading.removeFromLeft(heading.getWidth() / 2);
        g.drawFittedText(tr("Advanced settings"), left, juce::Justification::centredLeft, 1);
        g.drawFittedText(preset, heading, juce::Justification::centredRight, 1);
        g.setFont(juce::FontOptions(14.f, juce::Font::bold));
        for (size_t i = 0; i < menus.size(); ++i)
        {
            g.setColour(reverbLab::mint);
            g.drawFittedText(Helix13::parameterName(menuIds[i]), headings[i], juce::Justification::centredLeft, 1);
            PluginGraph::Plot {g, plots[i].withTrimmedTop(20).toFloat()}.drawGrid(reverbLab::mint.withAlpha(.15f));
        }

        const auto speed = lfoHz(sound[LfoRate]);
        const auto secondsShown = std::max(2., 1. / speed);
        const auto wave = rounded(3 * sound[LfoShape]);
        PluginGraph::Plot {g, plots[0].withTrimmedTop(20).toFloat()}.curve([&](float x) {
            const auto phase = x * speed * secondsShown;
            return static_cast<float>(.5 + .36 * lfoSignal(phase - std::floor(phase), wave));
        }, reverbLab::mint);

        // Echo train over four beats. The two taps use a 3:2 time ratio
        // and cross-feed, matching the delay lines in Engine::tick.
        const auto interval = (1 + rounded(3 * sound[DelayDivision])) / 16.f;
        const auto echo = PluginGraph::Plot {g, plots[1].withTrimmedTop(20).toFloat()};
        for (int side = 0; side < 2; ++side)
        {
            double strength = 1;
            float position = 0;
            for (int i = 0; strength > .01; ++i)
            {
                const bool left = (i + side) % 2 == 0;
                position += interval * (left ? 1.f : 2.f / 3);
                if (position > 1.001f) break;
                echo.bar(position + (left ? -.006f : .006f), static_cast<float>(.8 * strength),
                         left ? reverbLab::mint : reverbLab::amber, 4.f);
                strength *= feedbackGain(sound[Feedback]);
            }
        }
        g.setColour(reverbLab::mint);
        g.setFont(juce::FontOptions(13.f));
        g.drawText(juce::String(secondsShown, 1) + " s", plots[0].withHeight(18), juce::Justification::centredRight);
        g.drawText(tr("Four beats"), plots[1].withHeight(18), juce::Justification::centredRight);
        g.setColour(reverbLab::amber);
        g.setFont(juce::FontOptions(18.f, juce::Font::bold));
        for (size_t i = 0; i < dials.size(); ++i)
            g.drawText(Helix13::parameterText(dialIds[i], static_cast<float>(sound[dialIds[i]])),
                       readouts[i], juce::Justification::centred);
    }

private:
    static constexpr int gap = SettingsPanel::padding;
    static constexpr std::array menuIds {LfoShape, DelayDivision};
    static constexpr std::array dialIds {LfoRate, Spread, Feedback, RoomDecay};
    Params sound = defaults();
    juce::String preset;
    juce::Rectangle<int> screen, title;
    std::array<juce::Rectangle<int>, 2> plots, headings;
    std::array<juce::Rectangle<int>, 4> readouts;
    reverbLab::HardwareLook look;
    std::array<PluginValueButton, 2> menus;
    std::array<ValueHintSlider, 4> dials;
    std::array<juce::Label, 4> labels;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 4> bindings;
};
}
