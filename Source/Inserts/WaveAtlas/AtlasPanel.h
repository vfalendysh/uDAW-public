#pragma once

#include "WaveAtlas.h"

namespace studio::atlas
{
using Draft = PluginParameterDraft<Patch>;

class Panel final : public juce::Component, private juce::Timer
{
public:
    Panel(WaveAtlas&, Draft&);
    ~Panel() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void notify(const juce::String& text);
    static void drawFileIcon(juce::Graphics&, int choice);

private:
    struct Field
    {
        std::unique_ptr<ValueHintSlider> slider;
        std::unique_ptr<juce::SliderParameterAttachment> link;
        std::unique_ptr<instrumentPanel::IconChoiceMenu> menu;
        juce::Rectangle<int> label;
        juce::RangedAudioParameter* parameter = nullptr;
    };
    void timerCallback() override;
    void select(int tab);
    void place(size_t index, juce::Rectangle<int>);
    void paintWaves(juce::Graphics&) const;
    void paintFilters(juce::Graphics&) const;
    void paintMatrix(juce::Graphics&) const;
    void paintClock(juce::Graphics&) const;
    float value(size_t i) const;

    WaveAtlas& synth;
    FaderLook look {FaderLook::RotaryScale::valueArc};
    std::array<instrumentPanel::SwitchButton, 4> tabs;
    std::array<Field, total> fields;
    juce::Rectangle<int> heading, body;
    std::array<juce::Rectangle<int>, 7> captions;
    std::array<juce::Rectangle<int>, 4> graphs;
    int selected = 0, messageTicks = 0;
    juce::String message;
};
}
