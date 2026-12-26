#pragma once

#include "../Inserts/BuiltIn/AnalogSynth.h"
#include "TimelineControls.h"
#include "TransportControls.h"
#include "../Shared/Ui/PluginAbout.h"
#include "../Shared/Ui/PluginPresetPanel.h"
#include "../Shared/Ui/PluginValueButton.h"

namespace studio
{
class SynthView final : public juce::Component
{
public:
    SynthView(const SynthSettings& initial, bool playing, std::shared_ptr<bool> open) : presetsOpen(std::move(open))
    {
        page.useTitleCase();
        addAndMakeVisible(page);
        for (auto* frame : {&oscillators, &settings, &layerPanel}) page.addAndMakeVisible(*frame);
        constexpr std::array<const char*, 7> names {"Engine", "Oscillator A", "Oscillator B", "Octave B", "LFO sync", "Arpeggiator", "Transpose"};
        for (size_t i = 0; i < selectors.size(); ++i)
        {
            SettingsPanel::styleLabel(choiceLabels[i], names[i]);
            oscillators.addAndMakeVisible(*selectors[i]);
            oscillators.addAndMakeVisible(choiceLabels[i]);
        }
        waveA.setValueTitle(tr("Oscillator A waveform"));
        waveB.setValueTitle(tr("Oscillator B waveform"));
        octave.setValueTitle(tr("Oscillator B octave"));
        lfoRate.setValueTitle(tr("Tempo-synced LFO division"));
        arpRate.setValueTitle(tr("Tempo-synced arpeggiator division"));
        transpose.setValueTitle(tr("Transpose all oscillators"));
        engine.setValueTitle(tr("Synth engine"));
        engine.addItem(tr("Analog"), 1);
        engine.addItem(tr("FM"), 2);
        for (int semitone = -24; semitone <= 24; ++semitone)
            transpose.addItem(juce::String(semitone) + " st", semitone + 25);
        for (auto* choice : selectors)
            choice->onChange = [this] { changed(); };
        for (size_t i = 0; i < SynthSettings::shapes.size(); ++i)
        {
            waveA.addItem(SynthSettings::shapes[i], static_cast<int>(i) + 1);
            waveB.addItem(SynthSettings::shapes[i], static_cast<int>(i) + 1);
        }
        for (int i = -2; i <= 2; ++i)
            octave.addItem(juce::String(i) + (i == 1 || i == -1 ? " octave" : " octaves"), i + 3);
        arpRate.addItem(tr("Off"), 1);
        for (size_t i = 0; i < SynthSettings::divisions.size(); ++i)
        {
            lfoRate.addItem(SynthSettings::divisions[i], static_cast<int>(i) + 1);
            arpRate.addItem(SynthSettings::divisions[i], static_cast<int>(i) + 2);
        }
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            const auto& spec = SynthSettings::controls[i];
            auto& knob = knobs[i];
            knob.setTitle(spec.name);
            knob.setLookAndFeel(&look);
            knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            knob.setRange(spec.low, spec.high, 1);
            if (spec.low >= 3) knob.setSkewFactorFromMidPoint((spec.low * 3 + spec.high) / 4);
            knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            knob.setTextValueSuffix(spec.unit);
            knob.setPopupDisplayEnabled(true, true, this);
            setUiTooltip(knob, spec.name);
            knob.onValueChange = [this] { changed(); };
            settings.addAndMakeVisible(knob);
            SettingsPanel::styleLabel(knobLabels[i], spec.name);
            settings.addAndMakeVisible(knobLabels[i]);
        }
        for (auto& layer : layers)
        {
            layer.wave.setValueTitle(tr("Layer waveform"));
            for (size_t i = 0; i < SynthSettings::shapes.size(); ++i)
                layer.wave.addItem(tr(SynthSettings::shapes[i]), static_cast<int>(i) + 1);
            layer.wave.onChange = [this] { changed(); };
            layerPanel.addAndMakeVisible(layer.wave);
            for (auto* slider : {&layer.tuning, &layer.level})
            {
                slider->setLookAndFeel(&look);
                slider->setSliderStyle(juce::Slider::LinearHorizontal);
                slider->setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
                slider->setPopupDisplayEnabled(true, true, this);
                slider->setDoubleClickReturnValue(true, 0);
                slider->onValueChange = [this] { changed(); };
                layerPanel.addAndMakeVisible(*slider);
            }
            layer.tuning.setRange(-24, 24, 1);
            layer.tuning.setTextValueSuffix(" st");
            layer.level.setRange(0, 100, 1);
            layer.level.setTextValueSuffix("%");
            setUiTooltip(layer.tuning, "Transpose this layer in semitones.");
            setUiTooltip(layer.level, "Raise this level to add the layer. At zero the layer is off.");
        }
        play.setActive(playing);
        play.onClick = [this] {
            if (onTogglePlayback) play.setActive(onTogglePlayback());
        };
        addAndMakeVisible(play);
        for (auto* button : {&cancel, &apply})
        {
            styleButton(*button);
            addAndMakeVisible(*button);
        }
        cancel.onClick = [this] { close(); };
        apply.setColour(juce::TextButton::buttonColourId, interfaceColours.active);
        apply.onClick = [this] {
            auto patch = readControls();
            if (patch.valid() && onApply) onApply(patch);
            close();
        };
        for (size_t i = 0; i < layerCaptions.size(); ++i)
        {
            constexpr std::array captions {"Layer C", "Layer D", "Waveform", "Pitch", "Level"};
            SettingsPanel::styleLabel(layerCaptions[i], captions[i]);
            layerPanel.addAndMakeVisible(layerCaptions[i]);
        }
        SoundPresetBrowser::Options options {"Synth preset", "Analog Synth", TrackBadge::synth, "analog-preset", {}, {}, true};
        options.groups = {tr("Analog"), tr("FM")};
        for (size_t i = 0; i < SynthSettings::presets.size(); ++i)
        {
            const size_t group = SynthSettings::preset(static_cast<int>(i)).frequencyModulation ? 1 : 0;
            options.factory.push_back({tr(SynthSettings::presets[i]), options.groups[group], {}, group, i});
        }
        auto browser = std::make_unique<SoundPresetBrowser>(browserState, std::move(options));
        browser->onPreview = [this](const SoundPresetBrowser::Patch& patch) {
            load(SynthSettings::preset(static_cast<int>(patch.preset)));
            changed();
            return juce::String{};
        };
        browser->onClose = cancel.onClick;
        presets = std::make_unique<PluginPresetPanel>(*this, page, *presetsOpen, std::move(browser),
                                                      "analog-presets", "analog-preset-browser");
        page.layout = [this](juce::Rectangle<int> area) { layoutControls(area); };
        addPluginAbout(*this, {"Analog Synth", juce::JUCEApplication::getInstance()->getApplicationVersion(),
                               "uDAW", tr("Built-in"), true});
        load(initial);
        changed();
        setSize(720 + (*presetsOpen ? PluginPresetPanel::width : 0), 556);
        presets->show();
    }

    ~SynthView() override
    {
        for (auto& knob : knobs) knob.setLookAndFeel(nullptr);
        for (auto& layer : layers)
        {
            layer.tuning.setLookAndFeel(nullptr);
            layer.level.setLookAndFeel(nullptr);
        }
        if (onDismiss) onDismiss();
    }

    void paint(juce::Graphics& g) override { g.fillAll(panel); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(SettingsPanel::padding);
        auto footer = layoutSettingsFooter(area.removeFromBottom(settingsFooterHeight), cancel, apply);
        play.setBounds(footer.removeFromLeft(38));
        page.setBounds(getLocalBounds().withBottom(area.getBottom()));
    }

    void layoutControls(juce::Rectangle<int> area)
    {
        layerPanel.setBounds(area.removeFromBottom(SettingsPanel::heightForRows(3)));
        area.removeFromBottom(SettingsPanel::padding);
        oscillators.setBounds(area.removeFromLeft(280));
        area.removeFromLeft(SettingsPanel::padding);
        settings.setBounds(area);
        auto rows = oscillators.contentBounds();
        for (size_t i = 0; i < selectors.size(); ++i)
        {
            auto row = SettingsPanel::nextRow(rows);
            choiceLabels[i].setBounds(row.removeFromLeft(103));
            selectors[i]->setBounds(row.withTrimmedLeft(SettingsPanel::padding));
        }
        auto body = settings.contentBounds();
        for (int row = 0; row < 3; ++row)
        {
            const auto height = (body.getHeight() - (2 - row) * SettingsPanel::padding) / (3 - row);
            auto strip = SettingsPanel::nextRow(body, height);
            for (int i = 0; i < 3; ++i)
                SettingsPanel::layoutKnob(SettingsPanel::nextColumn(strip, 3-i), knobs[row*3+i], knobLabels[row*3+i], 18);
        }
        auto layerRows = layerPanel.contentBounds();
        for (int row = 0; row < 3; ++row)
        {
            auto strip = SettingsPanel::nextRow(layerRows);
            auto name = strip.removeFromLeft(74);
            if (row) layerCaptions[row-1].setBounds(name);
            strip.removeFromLeft(SettingsPanel::padding);
            for (int i = 0; i < 3; ++i)
            {
                auto cell = SettingsPanel::nextColumn(strip, 3-i);
                if (!row) layerCaptions[i+2].setBounds(cell);
                else
                {
                    auto& layer = layers[row-1];
                    std::array<juce::Component*, 3>{&layer.wave, &layer.tuning, &layer.level}[i]->setBounds(cell);
                }
            }
        }
    }

    std::function<void(SynthSettings)> onApply;
    std::function<void(SynthSettings)> onPreview;
    std::function<void()> onDismiss;
    std::function<bool()> onTogglePlayback;

private:
    void changed()
    {
        const auto label = engine.getSelectedId() == 2 ? "FM amount" : "Blend";
        setUiCaption(knobLabels[0], label);
        setUiCaption(choiceLabels[1], engine.getSelectedId() == 2 ? "Carrier" : "Oscillator A");
        setUiCaption(choiceLabels[2], engine.getSelectedId() == 2 ? "Modulator" : "Oscillator B");
        knobs[0].setTitle(tr(label));
        setUiTooltip(knobs[0], label);
        repaint();
        if (onPreview)
        {
            auto patch = readControls();
            if (patch.valid()) onPreview(patch);
        }
    }

    SynthSettings readControls() const
    {
        SynthSettings patch;
        patch.oscA = waveA.getSelectedId() - 1;
        patch.oscB = waveB.getSelectedId() - 1;
        patch.octaveB = octave.getSelectedId() - 3;
        patch.lfoRate = lfoRate.getSelectedId() - 1;
        patch.arpRate = arpRate.getSelectedId() - 1;
        patch.transpose = transpose.getSelectedId() - 25;
        patch.frequencyModulation = engine.getSelectedId() == 2;
        for (size_t i = 0; i < layers.size(); ++i)
            patch.layers[i] = {layers[i].wave.getSelectedId() - 1, static_cast<int>(layers[i].tuning.getValue()),
                               static_cast<float>(layers[i].level.getValue())};
        for (size_t i = 0; i < knobs.size(); ++i)
            patch.*SynthSettings::controls[i].value = static_cast<float>(knobs[i].getValue());
        return patch;
    }

    void load(const SynthSettings& patch)
    {
        waveA.setSelectedId(patch.oscA + 1, juce::dontSendNotification);
        waveB.setSelectedId(patch.oscB + 1, juce::dontSendNotification);
        octave.setSelectedId(patch.octaveB + 3, juce::dontSendNotification);
        lfoRate.setSelectedId(patch.lfoRate + 1, juce::dontSendNotification);
        arpRate.setSelectedId(patch.arpRate + 1, juce::dontSendNotification);
        transpose.setSelectedId(patch.transpose + 25, juce::dontSendNotification);
        engine.setSelectedId(patch.frequencyModulation ? 2 : 1, juce::dontSendNotification);
        for (size_t i = 0; i < layers.size(); ++i)
        {
            layers[i].wave.setSelectedId(patch.layers[i].shape + 1, juce::dontSendNotification);
            layers[i].tuning.setValue(patch.layers[i].semitones, juce::dontSendNotification);
            layers[i].level.setValue(patch.layers[i].level, juce::dontSendNotification);
        }
        for (size_t i = 0; i < knobs.size(); ++i)
            knobs[i].setValue(patch.*SynthSettings::controls[i].value, juce::dontSendNotification);
    }

    void close()
    {
        if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
            window->exitModalState(0);
    }

    SettingsPage page {"Analog Synth", "Synth engine", TrackBadge::synth, 0};
    SettingsPanel oscillators {"Oscillators"}, settings {"Processor settings"}, layerPanel {"Layers"};
    std::array<juce::Label, 7> choiceLabels;
    std::array<juce::Label, 9> knobLabels;
    std::array<juce::Label, 5> layerCaptions;
    std::shared_ptr<bool> presetsOpen;
    SoundPresetBrowser::ViewState browserState;
    std::unique_ptr<PluginPresetPanel> presets;
    PluginValueButton engine, waveA, waveB, octave, lfoRate, arpRate, transpose;
    FaderLook look {FaderLook::RotaryScale::valueArc};
    std::array<juce::Slider, 9> knobs;
    std::array<PluginValueButton*, 7> selectors {&engine, &waveA, &waveB, &octave, &lfoRate, &arpRate, &transpose};
    struct LayerControls { PluginValueButton wave; ValueHintSlider tuning, level; };
    std::array<LayerControls, 2> layers;
    TransportButton play {TransportButton::Action::play, "Play", "Play or pause to hear synth changes"};
    juce::TextButton cancel {tr("Cancel")}, apply {tr("Apply")};
};
}
