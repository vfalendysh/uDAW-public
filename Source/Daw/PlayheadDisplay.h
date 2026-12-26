#pragma once

#include "PlayheadStyle.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace studio
{
juce::Rectangle<int> playheadBounds(int x, int height, PlayheadStyle, int lineWidth = 1);
void paintPlayhead(juce::Graphics&, int x, int height, PlayheadAppearance, int lineWidth = 1);

class PlayheadPreview final : public juce::Component, private juce::Timer
{
public:
    void setStyle(PlayheadAppearance next) { appearance = next; repaint(); }
    void paint(juce::Graphics&) override;
    void visibilityChanged() override;
    static void draw(juce::Graphics&, int width, int height, int x, PlayheadAppearance);

private:
    void timerCallback() override;
    PlayheadAppearance appearance;
};
}
