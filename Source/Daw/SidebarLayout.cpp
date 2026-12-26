#include "SidebarLayout.h"
#include "../Shared/Ui/ControlStyle.h"

namespace studio::sidebar
{
namespace
{
constexpr int stroke = 1;
constexpr int inset = stroke + leftPanelPadding;
constexpr int smallBadge = 24;
constexpr int step = channelButtonSize + channelButtonGap;
constexpr int largeCentre = inset + largeBadge / 2;
constexpr int smallCentre = inset + smallBadge / 2;

juce::Rectangle<int> lastButton(int right, int top)
{
    return {right - channelButtonSize, top, channelButtonSize, channelButtonSize};
}
}

juce::Colour selectionOverlay()
{
    return isLightScheme() ? accent.interpolatedWith(text, 0.28f).withAlpha(0.32f)
                           : juce::Colours::white.withAlpha(0.15f / 1.15f);
}

void paintSelectionEdge(juce::Graphics& g, juce::Rectangle<int> lane, juce::Colour colour)
{
    const juce::Graphics::ScopedSaveState clip(g);
    juce::Path outline;
    outline.addRoundedRectangle(lane.toFloat(), 5.0f);
    g.reduceClipRegion(outline);
    g.setColour(colour);
    g.fillRect(lane.withWidth(selectionWidth).reduced(0, stroke));
    g.setColour(colour.withAlpha(0.74f));
    g.drawRoundedRectangle(lane.toFloat().reduced(0.5f), 4.5f, 1.0f);
}

// Use the fewest rows that fit, then balance their lengths. The first
// full row still ends at the inset from the sidebar divider.
SelectorGrid::SelectorGrid(int left, int right, int y, int count)
    : top(y)
{
    const int capacity = std::max(1, (right - left + channelButtonGap) / step);
    const int rows = std::max(1, (count + capacity - 1) / capacity);
    columns = std::max(1, (count + rows - 1) / rows);
    x = right + channelButtonGap - columns * step;
}

juce::Rectangle<int> SelectorGrid::at(int index) const
{
    const int column = index % columns;
    const int row = index / columns;
    return {x + column * step, top + row * step, channelButtonSize, channelButtonSize};
}

MixerLayout mixer(juce::Rectangle<int> pane, bool smallIcons, int titleWidth)
{
    const auto inner = pane.withTrimmedLeft(selectionWidth).withTrimmedTop(stroke)
                           .reduced(stroke, 0).reduced(leftPanelPadding);
    const auto close = lastButton(inner.getRight(), inner.getY());
    // Leave an empty button slot between the reference pair and Close.
    const auto reference = close.translated(-2 * step, 0);
    const auto mix = reference.translated(-step, 0);
    const int size = smallIcons ? smallBadge : largeBadge;
    const auto badge = inner.withSize(size, size);
    const int titleX = badge.getRight() + leftPanelPadding;
    const int width = std::clamp(mix.getX() - titleX, 0, titleWidth);
    return {badge, {titleX, inner.getY(), width, channelButtonSize}, mix, reference,
            close, inner.withTop(close.getBottom() + leftPanelPadding)};
}

AnalysisLayout analysis(int width, bool smallIcons, int count)
{
    const int centre = smallIcons ? smallCentre : largeCentre;
    const juce::Rectangle<int> badge{centre - smallBadge / 2, inset, smallBadge, smallBadge};
    // Account for the label bearing when aligning the first letters with Master.
    const int titleX = inset + leftPanelPadding + (smallIcons ? smallBadge : largeBadge) - 1;
    const int right = width - inset;
    const auto hide = lastButton(right, inset);
    const auto reset = hide.translated(-step, 0);
    return {badge, {titleX, hide.getY(),
                    reset.getX() - leftPanelPadding - titleX, channelButtonSize},
            reset, hide, {titleX, right, hide.getBottom() + leftPanelPadding, count}};
}

SelectorGrid mixerSelectors(int width, bool smallIcons, int count)
{
    return {(smallIcons ? smallBadge : largeBadge) + leftPanelPadding, width, 0, count};
}

juce::Rectangle<int> mixerPlot(juce::Rectangle<int> bounds, int lastRowBottom)
{
    return bounds.withTrimmedTop(lastRowBottom + leftPanelPadding);
}

juce::Rectangle<int> chartArea(juce::Rectangle<int> plot)
{
    return plot.reduced(inset, 0).withTrimmedTop(8).withTrimmedBottom(inset);
}
}
