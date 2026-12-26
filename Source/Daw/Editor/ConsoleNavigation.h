#pragma once
#include "../ConsoleChannel.h"
#include "../ConsoleLayout.h"

namespace studio::app
{
class ConsoleModeButton final : public juce::Button
{
public:
    ConsoleModeButton(ConsoleMode kind, const char* caption) : juce::Button(caption), mode(kind)
    {
        setUiTitle(*this, caption);
        setUiTooltip(*this, caption);
        setMouseClickGrabsKeyboardFocus(false);
    }

    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        drawChannelButtonFace(g, getLocalBounds(), getToggleState(), isEnabled(), hover, down, interfaceColours.active);
        g.setColour(studio::text);
        const int columns = mode == ConsoleMode::normal ? 2 : 4;
        const int lines = mode == ConsoleMode::overview ? 2 : 1;
        for (int col = 0; col < columns; ++col)
            for (int row = 0; row < lines; ++row)
                g.drawRect(4 + col * 12 / columns, 4 + row * 12 / lines, 12 / columns - 1, 12 / lines - 1);
        if (hasKeyboardFocus(false))
        {
            g.setColour(accent);
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.75f), 4, 1.5f);
        }
    }
    const ConsoleMode mode;
};

// Give each track an accessible jump target. Keep groups of eight distinguishable.
class ConsoleJump final : public juce::Button
{
public:
    explicit ConsoleJump(int slot) : juce::Button(juce::String(slot + 1).paddedLeft('0', 2))
    {
        setComponentID("console-jump-" + juce::String(slot));
        setMouseClickGrabsKeyboardFocus(false);
    }
    void sync(const Track& track, bool active)
    {
        const auto colour = trackColour(track);
        if (tint != colour) { tint = colour; repaint(); }
        const auto caption = getButtonText() + "  " + track.name;
        if (getTitle() != caption) { setTitle(caption); setTooltip(caption); }
        setToggleState(active, juce::dontSendNotification);
    }
    void showRange(bool visible)
    {
        if (std::exchange(inRange, visible) != visible) repaint();
    }
    void paintButton(juce::Graphics& g, bool hover, bool down) override
    {
        const auto bounds = getLocalBounds().toFloat();
        const bool current = getToggleState();
        g.setColour(panel.interpolatedWith(current ? accent : tint, current || down ? 0.55f : hover || inRange ? 0.32f : 0.1f));
        g.fillRoundedRectangle(bounds, 4);
        g.setColour(inRange ? tint.brighter(0.4f) : tint);
        g.fillRoundedRectangle(bounds.withTrimmedTop(17), 1.5f);
        g.setColour(studio::text);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText(getButtonText(), getLocalBounds().withTrimmedBottom(2), juce::Justification::centred);
        if (current || hasKeyboardFocus(false)) g.drawRoundedRectangle(bounds.reduced(0.75f), 4, 1.5f);
    }
private:
    juce::Colour tint;
    bool inRange = false;
};
}
