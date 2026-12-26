#pragma once
#include "TimelineControls.h"

namespace studio
{
// Shared by the routing controls and the mixer strip beneath them.
struct ConsoleLayout
{
    static constexpr int separateReadoutHeight = 584;
    static constexpr int captionHeight = 12;
    static constexpr int captionGap = 4;
    static constexpr int dialPitch = primaryBadgeSize + captionHeight + captionGap;
    static constexpr int extraHeight = 3 * dialPitch;
    static constexpr int buttonPitch = channelButtonSize + channelButtonGap;
    static constexpr int buttonSpan = 3 * buttonPitch - channelButtonGap;
    static constexpr int pairHeight = 2 * buttonPitch - channelButtonGap;
    static constexpr int narrowWidth = 64, stackedHeader = trackLaneBadgeSize + 18;
    bool slim;
    juce::Rectangle<int> header, route, slots, sends, dials, switches, fader;

    // Budget against the actual strip, after its optional bottom readout.
    // Round down to complete rows and leave the remainder for the fader.
    static int insertCapacity(int stripHeight, bool extended)
    {
        constexpr int fixed = 2 * (leftPanelPadding + 1) + trackLaneBadgeSize + channelButtonSize
                            + 2 * pairHeight + primaryBadgeSize + captionHeight + 6 * leftPanelPadding;
        const int budget = std::max(0, stripHeight - fixed - (extended ? extraHeight : 0)) / 3;
        return std::clamp((budget + channelButtonGap) / buttonPitch, 1, PluginRuntime::maxSlots);
    }

    ConsoleLayout(juce::Rectangle<int> bounds, int insertRows, bool extended, bool narrow = false, bool overview = false)
        : slim(narrow)
    {
        auto area = bounds.reduced(leftPanelPadding + 1);
        header = area.removeFromTop(slim ? stackedHeader : trackLaneBadgeSize);
        area.removeFromTop(leftPanelPadding);
        if (!overview)
        {
            route = area.removeFromTop(channelButtonSize);
            area.removeFromTop(leftPanelPadding);
            if (insertRows > 0)
            {
                slots = area.removeFromTop(insertRows * buttonPitch - channelButtonGap);
                area.removeFromTop(leftPanelPadding);
            }
            sends = area.removeFromTop(pairHeight);
            area.removeFromTop(leftPanelPadding);
        }
        dials = area.removeFromTop(primaryBadgeSize + captionHeight + (extended ? extraHeight : 0));
        area.removeFromTop(leftPanelPadding);
        switches = area.removeFromTop(pairHeight + (slim && !overview ? buttonPitch : 0));
        area.removeFromTop(leftPanelPadding);
        fader = area;
    }

    void dial(juce::Slider& knob, juce::Label& caption)
    {
        auto cell = dials.removeFromTop(primaryBadgeSize + captionHeight);
        dials.removeFromTop(captionGap);
        caption.setBounds(cell.removeFromBottom(captionHeight));
        knob.setBounds(cell.withSizeKeepingCentre(primaryBadgeSize, primaryBadgeSize));
    }

    juce::Rectangle<int> button(int slot) const
    {
        const int columns = slim ? 2 : 3;
        const int span = columns * buttonPitch - channelButtonGap;
        return {switches.getCentreX() - span / 2 + (slot % columns) * buttonPitch,
                switches.getY() + (slot / columns) * buttonPitch, channelButtonSize, channelButtonSize};
    }
};
}
