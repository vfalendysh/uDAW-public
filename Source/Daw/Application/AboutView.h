#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace studio::app
{
class AboutView final : public juce::Component
{
public:
    AboutView();
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    juce::ImageComponent logo {"uDAW logo"};
    juce::Label versionLabel, vision {{}, "Vision: vfalendysh"}, coding {{}, "Coding: codex"};
    juce::TextButton close {"Close"}, github {"GitHub"};
    juce::TooltipWindow tooltip {this, 550};
};
}
