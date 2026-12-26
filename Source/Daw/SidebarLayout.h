#pragma once

#include <juce_graphics/juce_graphics.h>

namespace studio::sidebar
{
inline constexpr int selectionWidth = 6;
inline constexpr int largeBadge = 36;

juce::Colour selectionOverlay();
void paintSelectionEdge(juce::Graphics&, juce::Rectangle<int> lane, juce::Colour colour);

struct SelectorGrid
{
    SelectorGrid(int left, int right, int y, int count);
    juce::Rectangle<int> at(int index) const;

private:
    int columns, x, top;
};

struct MixerLayout
{
    juce::Rectangle<int> badge, title, mix, reference, close, visualizer;
};

struct AnalysisLayout
{
    juce::Rectangle<int> badge, title, reset, hide;
    SelectorGrid selectors;
};

MixerLayout mixer(juce::Rectangle<int> pane, bool smallIcons, int titleWidth);
AnalysisLayout analysis(int width, bool smallIcons, int count);
SelectorGrid mixerSelectors(int width, bool smallIcons, int count);
juce::Rectangle<int> mixerPlot(juce::Rectangle<int> bounds, int lastRowBottom);
juce::Rectangle<int> chartArea(juce::Rectangle<int> plot);
}
