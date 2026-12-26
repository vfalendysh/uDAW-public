#pragma once

#include "SettingsPanel.h"

namespace studio
{
// An in-place page switch. The editor owns one draft and the preset drawer for both pages.
class AdvancedSettingsButton final : public juce::TextButton
{
public:
    AdvancedSettingsButton()
    {
        styleButton(*this);
        setComponentID("advanced-settings");
        setWantsKeyboardFocus(true);
        setClickingTogglesState(true);
        updateAction();
        onClick = [this] {
            updateAction();
            if (onPageChange) onPageChange(getToggleState());
        };
    }

    std::function<void(bool)> onPageChange;

private:
    void updateAction()
    {
        if (getToggleState())
        {
            setUiTitle(*this, "Back to quick controls");
            setUiTooltip(*this, "Back to quick controls");
        }
        else
        {
            setUiTitle(*this, "Advanced settings");
            setUiTooltip(*this, "Advanced settings");
        }
        setName(getTitle());
    }

    void paintButton(juce::Graphics& g, bool over, bool down) override
    {
        auto& look = getLookAndFeel();
        const auto active = getToggleState();
        look.drawButtonBackground(g, *this, findColour(active ? buttonOnColourId : buttonColourId), over, down);
        const auto* header = dynamic_cast<PluginHeaderLook*>(&look);
        const auto ink = header && header->instrument ? juce::Colour(0xff29271f)
                                                     : (active ? accent : (over || down ? studio::text : secondary));
        g.setColour(ink.withMultipliedAlpha(isEnabled() ? 1.0f : 0.42f));
        const auto c = getLocalBounds().toFloat().getCentre();
        if (active)
        {
            juce::Path back;
            back.startNewSubPath(c.x - 1, c.y - 7);
            back.lineTo(c.x - 8, c.y);
            back.lineTo(c.x - 1, c.y + 7);
            back.startNewSubPath(c.x - 8, c.y);
            back.lineTo(c.x + 8, c.y);
            g.strokePath(back, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
            return;
        }
        for (int row = -1; row <= 1; ++row)
        {
            const auto x = c.x + (row == 0 ? 3.f : -3.f);
            const auto y = c.y + 6.f * row;
            g.drawLine(c.x - 8, y, c.x + 8, y, 1.6f);
            g.fillEllipse(x - 2.2f, y - 2.2f, 4.4f, 4.4f);
        }
    }
};
}
