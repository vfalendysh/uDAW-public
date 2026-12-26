#pragma once

#include "PluginPresetPanel.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace studio
{
class ReverbEditor : public juce::AudioProcessorEditor
{
protected:
    ReverbEditor(juce::AudioProcessor& processor, bool& presetPanelOpen)
        : AudioProcessorEditor(processor), panelOpen(presetPanelOpen) {}

    void setInitialEditorSize(int width, int height)
    {
        setSize(width + (panelOpen ? PluginPresetPanel::width : 0), height);
    }

    using SpaceControls = instrumentPanel::SpaceControls;
    void setSpaceEditorSize() { setInitialEditorSize(SpaceControls::width, SpaceControls::height); }

    void addPresetPanel(SettingsPage& page, SoundPresetBrowser::Options options, const char* buttonId,
                        const char* panelId, std::function<void(size_t)> select, std::function<void()> cancel,
                        std::function<std::optional<size_t>()> current = {}, std::function<juce::String()> customName = {})
    {
        options.sidePanel = true;
        options.instrument = true;
        page.useInstrumentHeader();
        for (const auto& patch : options.factory)
            presetName.names.push_back(patch.name);
        presetName.current = current;
        presetName.customName = std::move(customName);
        page.addAndMakeVisible(presetName);
        auto browser = std::make_unique<SoundPresetBrowser>(browserState, std::move(options));
        browser->onPreview = [this, select = std::move(select)](const SoundPresetBrowser::Patch& patch) {
            select(patch.preset);
            presetName.refresh();
            return juce::String{};
        };
        browser->onClose = std::move(cancel);
        presets = std::make_unique<PluginPresetPanel>(*this, page, panelOpen, std::move(browser), buttonId, panelId);
        presets->current = std::move(current);
        presets->show();
        presetName.refresh();
    }

    void styleDial(ValueHintSlider& dial, const juce::String& caption)
    {
        SettingsPanel::styleParameterSlider(dial, knobLook, caption, true);
    }

    void closeEditorWindow() { closePluginEditorWindow(*this); }

    static constexpr int standardSpaceDialSize = SpaceControls::dialSize;

    class StampedLegend final : public juce::Label
    {
    public:
        static constexpr int captionHeight = SpaceControls::labelHeight;
        StampedLegend() { setInterceptsMouseClicks(false, false); }

        void paint(juce::Graphics& g) override
        {
            g.setColour(reverbLab::ink);
            g.setFont(juce::FontOptions(static_cast<float>(SpaceControls::dialCaptionFontSize), juce::Font::bold));
            g.drawFittedText(getText(), getLocalBounds(), juce::Justification::centred, 1);
        }
    };

    void paint(juce::Graphics& g) override { instrumentPanel::paint(g, getLocalBounds()); }

    void layoutSpaceFooter(SettingsPage& page, juce::Button& cancel, juce::Button& ok)
    {
        instrumentPanel::layout(getLocalBounds(), page, cancel, ok);
    }

    using KnobPlate = juce::Component;
    using PresetPosition = instrumentPanel::PresetPosition;

    template<size_t N, typename Label>
    juce::Rectangle<int> layoutKnobPlate(juce::Rectangle<int> body, juce::Component& visualization, juce::Component& controls,
                                         KnobPlate& plate, std::array<ValueHintSlider, N>& dials, std::array<Label, N>& labels,
                                         int dialSize, PresetPosition presetPosition = PresetPosition::screen)
    {
        const auto rack = SpaceControls::reserve(body, dialSize, Label::captionHeight);
        visualization.setBounds(body);
        controls.setBounds(rack);
        plate.setBounds(controls.getLocalBounds());
        const auto switches = SpaceControls::selectorRow(plate.getLocalBounds());
        auto row = SpaceControls::dialRow(plate.getLocalBounds(), static_cast<int>(N));
        const auto pitch = row.getWidth() / static_cast<int>(N);
        for (size_t i = 0; i < N; ++i)
        {
            auto column = row.removeFromLeft(pitch);
            auto dial = column.removeFromTop(dialSize);
            dials[i].setBounds(dial.withSizeKeepingCentre(dialSize, dialSize));
            labels[i].setBorderSize({});
            labels[i].setBounds(column.withHeight(Label::captionHeight));
        }
        if (presetPosition == PresetPosition::controlRow)
            presetName.placeOnFaceplate(switches.translated(rack.getX(), rack.getY()));
        else
            presetName.placeOnScreen(body.toFloat());
        return switches;
    }

private:
    bool& panelOpen;
    reverbLab::HardwareLook knobLook;
    instrumentPanel::PresetName presetName {"reverb-screen-preset"};
    SoundPresetBrowser::ViewState browserState;
    std::unique_ptr<PluginPresetPanel> presets;
};
}
