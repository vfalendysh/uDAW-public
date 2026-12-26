#pragma once

#include "VowelPatch.h"
#include "../../Shared/Ui/InstrumentPanel.h"
#include "../../Shared/Ui/PluginParameterDraft.h"

namespace studio::vowel
{
class AdvancedPanel final : public juce::Component
{
public:
    AdvancedPanel(const std::array<juce::AudioParameterFloat*, count>& controls, PluginParameterDraft<Patch>& draft)
    {
        setComponentID("vowel-advanced");
        for (size_t i = 0; i < formantCount; ++i)
        {
            const auto caption = trf("Formant {0}", {juce::String(static_cast<int>(i + 1))});
            auto& panel = formants[i];
            panel = std::make_unique<SettingsPanel>(caption.toRawUTF8());
            panel->useFaceplateFrame();
            addAndMakeVisible(*panel);
            bind(*panel, firstBandwidth + i, "Bandwidth", draft.parameter(*controls[firstBandwidth + i]));
            bind(*panel, firstLevel + i, "Level", draft.parameter(*controls[firstLevel + i]));
        }
        source.useFaceplateFrame();
        addAndMakeVisible(source);
        bind(source, directSource, "Direct source", draft.parameter(*controls[directSource]));
    }

    void resized() override
    {
        using Layout = instrumentPanel::SynthControls;
        const auto row = getLocalBounds().withSizeKeepingCentre(getWidth(), juce::jmin(154, getHeight()));
        constexpr std::array columns {2, 2, 2, 2, 1};
        const auto panels = Layout::panelBounds(row, columns);
        for (size_t i = 0; i < formantCount; ++i)
        {
            formants[i]->setBounds(panels[i]);
            auto group = formants[i]->contentBounds();
            place(firstBandwidth + i, SettingsPanel::nextColumn(group, 2));
            place(firstLevel + i, group);
        }
        source.setBounds(panels.back());
        place(directSource, source.contentBounds());
    }

private:
    void bind(SettingsPanel& panel, size_t index, const char* caption, juce::RangedAudioParameter& parameter)
    {
        auto& field = fields[index - quickCount];
        instrumentPanel::styleHardwareDial(field.slider, field.label, look, parameter);
        field.slider.setName(field.slider.getTitle());
        field.slider.setComponentID("vowel-" + parameter.paramID);
        field.slider.setScrollWheelEnabled(false);
        setUiCaption(field.label, caption);
        field.value.setColour(juce::Label::textColourId, reverbLab::ink);
        field.value.setJustificationType(juce::Justification::centred);
        field.value.setBorderSize({});
        field.value.setAccessible(false);
        panel.addAndMakeVisible(field.slider);
        panel.addAndMakeVisible(field.label);
        panel.addAndMakeVisible(field.value);
        field.link = std::make_unique<juce::SliderParameterAttachment>(parameter, field.slider, nullptr);
        field.readout = std::make_unique<juce::ParameterAttachment>(parameter, [&field](float value) {
            field.value.setText(juce::String(juce::roundToInt(value)) + " %", juce::dontSendNotification);
        });
        field.readout->sendInitialUpdate();
    }

    void place(size_t index, juce::Rectangle<int> cell)
    {
        auto& field = fields[index - quickCount];
        constexpr auto height = instrumentPanel::compactKnobHeight + 18;
        cell = cell.withSizeKeepingCentre(cell.getWidth(), std::min(cell.getHeight(), height));
        instrumentPanel::placeCompactKnob(cell, field.slider, field.label);
        field.value.setBounds(cell.removeFromBottom(18));
    }

    struct Field
    {
        juce::Label label, value;
        ValueHintSlider slider;
        std::unique_ptr<juce::SliderParameterAttachment> link;
        std::unique_ptr<juce::ParameterAttachment> readout;
        ~Field() { slider.setLookAndFeel(nullptr); }
    };
    std::array<std::unique_ptr<SettingsPanel>, formantCount> formants;
    SettingsPanel source {"Source"};
    reverbLab::HardwareLook look;
    std::array<Field, count - quickCount> fields;
};
}
