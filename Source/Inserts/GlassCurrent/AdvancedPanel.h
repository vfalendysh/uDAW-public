#pragma once

#include "Patch.h"
#include "../../Shared/Ui/InstrumentPanel.h"
#include "../../Shared/Ui/PluginParameterDraft.h"

namespace studio::glassCurrent
{
class AdvancedPanel final : public juce::Component
{
public:
    AdvancedPanel(const std::array<juce::AudioParameterFloat*, advancedCount>& controls, PluginParameterDraft<Patch>& draft)
    {
        setComponentID("glass-advanced");
        for (auto* panel : {&tone, &cutoffPanel, &phasePanel})
        {
            panel->useFaceplateFrame();
            addAndMakeVisible(*panel);
        }

        constexpr std::array labels {"Attack", "Decay", "Sustain", "Release", "Depth", "Depth",
                                     "Mod wheel", "Pressure", "Mod wheel", "Pressure"};
        for (size_t i = 0; i < fields.size(); ++i)
        {
            auto& panel = i < cutoffExpression ? tone :
                (i == cutoffExpression || i == cutoffWheel || i == cutoffPressure ? cutoffPanel : phasePanel);
            auto& field = fields[i];
            auto& parameter = draft.parameter(*controls[i]);
            instrumentPanel::styleHardwareDial(field.slider, field.label, look, parameter);
            field.slider.setName(field.slider.getTitle());
            field.slider.setComponentID("glass-" + parameter.paramID);
            field.slider.setScrollWheelEnabled(false);
            setUiCaption(field.label, labels[i]);
            field.value.setColour(juce::Label::textColourId, reverbLab::ink);
            field.value.setJustificationType(juce::Justification::centred);
            field.value.setBorderSize({});
            field.value.setAccessible(false);
            panel.addAndMakeVisible(field.label);
            panel.addAndMakeVisible(field.slider);
            panel.addAndMakeVisible(field.value);
            field.attachment = std::make_unique<juce::SliderParameterAttachment>(parameter, field.slider, nullptr);
            field.readout = std::make_unique<juce::ParameterAttachment>(parameter, [&field, &parameter, i](float value) {
                auto text = parameter.getText(parameter.convertTo0to1(value), 32);
                if (i >= cutoffExpression || value >= 0.f) text += " " + parameter.getLabel();
                field.value.setText(text, juce::dontSendNotification);
            });
            field.readout->sendInitialUpdate();
        }
    }

    void resized() override
    {
        const auto row = getLocalBounds().withSizeKeepingCentre(getWidth(), std::min(getHeight(), 160));
        const auto bounds = instrumentPanel::SynthControls::panelBounds(row, std::array {4, 3, 3});
        tone.setBounds(bounds[0]);
        cutoffPanel.setBounds(bounds[1]);
        phasePanel.setBounds(bounds[2]);
        place(tone, {toneAttack, toneDecay, toneSustain, toneRelease});
        place(cutoffPanel, {cutoffExpression, cutoffWheel, cutoffPressure});
        place(phasePanel, {phaseExpression, phaseWheel, phasePressure});
    }

private:
    void place(SettingsPanel& panel, std::initializer_list<AdvancedDial> controls)
    {
        auto row = panel.contentBounds();
        constexpr auto valueHeight = 18;
        constexpr auto height = instrumentPanel::compactKnobHeight + valueHeight;
        auto remaining = static_cast<int>(controls.size());
        for (const auto i : controls)
        {
            auto& field = fields[i];
            auto cell = SettingsPanel::nextColumn(row, remaining--);
            cell = cell.withSizeKeepingCentre(cell.getWidth(), std::min(cell.getHeight(), height));
            instrumentPanel::placeCompactKnob(cell, field.slider, field.label);
            field.value.setBounds(cell.removeFromBottom(valueHeight));
        }
    }

    struct Field
    {
        juce::Label label, value;
        ValueHintSlider slider;
        std::unique_ptr<juce::SliderParameterAttachment> attachment;
        std::unique_ptr<juce::ParameterAttachment> readout;
        ~Field() { slider.setLookAndFeel(nullptr); }
    };
    SettingsPanel tone {"Tone envelope"}, cutoffPanel {"Cutoff expression"}, phasePanel {"Phase modulation expression"};
    reverbLab::HardwareLook look;
    std::array<Field, advancedCount> fields;
};
}
