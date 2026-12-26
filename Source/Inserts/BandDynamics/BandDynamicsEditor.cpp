#include "BandDynamics.h"

namespace studio
{
namespace
{
constexpr std::array groups {"Balance", "Lift", "Control"};
constexpr std::array<FactoryEffectPreset<21>, 10> factory {{
    {"Soft balance", 0, {210,3400,-72,6,85,0,
        -20,1.3f,2,15,150, -20,1.3f,2,15,150, -20,1.3f,2,15,150}},
    {"Tight ensemble", 0, {170,2850,-68,4,75,0,
        -18,1,3,27,160, -22,1.3f,2,12,110, -25,1.2f,1.7f,5,92}},
    {"Parallel motion", 0, {270,4200,-72,9,48,-1,
        -21,1.4f,4,45,240, -25,1.8f,4,20,95, -28,1.5f,3,7,80}},
    {"Quiet centre", 1, {210,3400,-64,8,100,0,
        -24,1,1,24,210, -18,2,1,6,80, -26,1,1,6,65}},
    {"Low detail", 1, {260,3200,-70,6,100,-1,
        -22,2.4f,1.5f,18,210, -24,1,1,10,120, -26,1,1,8,100}},
    {"Breath lift", 1, {190,4600,-61,4,82,0,
        -22,1,1,22,180, -21,1.2f,1,14,135, -25,2,1.5f,4,65}},
    {"Firm bottom", 2, {190,3300,-75,0,100,0,
        -24,1,4,32,155, -20,1,1,10,100, -20,1,1,10,80}},
    {"Even voice", 2, {240,4400,-62,5,90,0,
        -20,1,1.5f,24,175, -19,1.4f,3,7,120, -24,1,3,3,75}},
    {"Top restraint", 2, {165,5300,-65,0,100,0,
        -24,1,1,18,210, -24,1,1,12,120, -28,1,5,2,58}},
    {"Neutral split", 0, {210,3400,-72,6,100,0,
        -20,1,1,15,150, -20,1,1,15,150, -20,1,1,15,150}},
}};
}

class BandDynamics::Panel final : public juce::Component, private juce::Timer
{
public:
    Panel(BandDynamics& owner, std::shared_ptr<Draft> parameters) : effect(owner), draft(std::move(parameters))
    {
        for (int i = 0; i < 3; ++i)
            for (int row = 0; row < 5; ++row)
            {
                auto& slider = sliders[i][row];
                const auto& parameter = *effect.controls[i][row];
                SettingsPanel::styleParameterSlider(slider, look, parameter.getName(64));
                slider.setComponentID(parameter.paramID);
                slider.setScrollWheelEnabled(false);
                addAndMakeVisible(slider);
                links[i][row] = std::make_unique<juce::SliderParameterAttachment>(draft->parameter(parameter), slider, nullptr);
            }
        startTimerHz(20);
    }

    ~Panel() override
    {
        for (auto& band : sliders)
            for (auto& slider : band) slider.setLookAndFeel(nullptr);
    }

    void resized() override
    {
        if (getWidth() < 300) return;
        auto area = getLocalBounds().reduced(reverbLab::screenGlassInset + SettingsPanel::padding);
        for (int i = 0; i < 3; ++i)
        {
            auto column = SettingsPanel::nextColumn(area, 3 - i);
            headers[i] = column.removeFromTop(24);
            column.removeFromTop(SettingsPanel::padding);
            for (int row = 0; row < 5; ++row)
            {
                auto line = SettingsPanel::nextRow(column);
                captions[i][row] = line.removeFromLeft(74);
                line.removeFromLeft(SettingsPanel::padding);
                sliders[i][row].setBounds(line);
            }
        }
    }

    void paint(juce::Graphics& g) override
    {
        constexpr std::array labels {"Threshold", "Up ratio", "Down ratio", "Attack", "Release"};
        reverbLab::screen(g, getLocalBounds().toFloat());
        for (int i = 0; i < 3; ++i)
        {
            auto header = headers[i];
            const auto gain = effect.engine.gainDb(i);
            const auto colour = gain < 0 ? reverbLab::amber : reverbLab::mint;
            g.setFont(juce::FontOptions(14.f, juce::Font::bold));
            g.setColour(reverbLab::mint);
            g.drawText(tr(names[i]), header.removeFromLeft(60), juce::Justification::centredLeft);
            g.setColour(colour);
            g.drawText((gain > .05f ? "+" : "") + juce::String(std::abs(gain) < .05f ? 0.f : gain, 1) + " dB",
                       header.removeFromRight(80), juce::Justification::centredRight);
            const auto y = header.getCentreY(), centre = header.getCentreX();
            g.setColour(reverbLab::mint.withAlpha(.20f));
            g.fillRect(header.getX(), y - 2, header.getWidth(), 4);
            const auto width = juce::roundToInt(header.getWidth() * std::clamp(gain / 36.f, -.5f, .5f));
            g.setColour(colour);
            g.fillRect(centre + std::min(0, width), y - 3, std::abs(width), 6);
            g.fillRect(centre, y - 5, 1, 10);

            g.setFont(juce::FontOptions(12.f));
            g.setColour(reverbLab::mint);
            for (int row = 0; row < 5; ++row)
                g.drawFittedText(tr(labels[row]), captions[i][row], juce::Justification::centredLeft, 1);
        }
    }

private:
    void timerCallback() override { if (isShowing()) repaint(); }
    BandDynamics& effect;
    std::shared_ptr<Draft> draft;
    FaderLook look {FaderLook::RotaryScale::valueArc};
    std::array<juce::Rectangle<int>, 3> headers;
    std::array<std::array<juce::Rectangle<int>, 5>, 3> captions;
    std::array<std::array<ValueHintSlider, 5>, 3> sliders;
    std::array<std::array<std::unique_ptr<juce::SliderParameterAttachment>, 5>, 3> links;
};

juce::AudioProcessorEditor* BandDynamics::createEditor()
{
    auto draft = std::make_shared<Draft>(*this);
    auto* editor = new EffectEditor(*this, "Band Dynamics", "Lift quieter details and control peaks in three bands.",
                                    nullptr, {}, std::make_unique<Panel>(*this, draft), 244, 932,
                                    [this](const auto& control) { return control.getParameterIndex() <= output->getParameterIndex(); });
    editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow,
                                  EffectEditor::SelectorCaptions::visible, instrumentPanel::SpaceControls::groupGap, 4);
    return addEffectPresets(editor, *this, "Band Dynamics presets", factory, groups, audition, draft);
}
}
