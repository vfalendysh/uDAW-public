#pragma once

#include "ControlStyle.h"

namespace studio
{
namespace AudioToolStyle
{
inline constexpr int gutter = leftPanelPadding, displayPadding = 32;
inline constexpr int displayWidth = 484, statusHeight = 16, readoutHeight = 32;
inline constexpr int contentWidth = displayWidth + 2 * gutter;
inline const juce::Colour displayBackground {0xff101621}, displayOutline {0xff354153};
inline juce::FontOptions readoutFont() { return juce::FontOptions(30.0f, juce::Font::bold); }

inline void paintBackground(juce::Graphics& g, int height)
{
    const auto top = isLightScheme() ? panel.brighter(0.10f) : juce::Colour(0xff252e40);
    const auto bottom = isLightScheme() ? panel.darker(0.06f) : juce::Colour(0xff141923);
    g.setGradientFill(juce::ColourGradient(top, 0, 0, bottom,
                                          0, static_cast<float>(height), false));
    g.fillAll();
}

inline void paintDisplay(juce::Graphics& g, juce::Rectangle<int> bounds)
{
    const auto area = bounds.toFloat().reduced(0.5f);
    g.setColour(isLightScheme() ? background : displayBackground);
    g.fillRoundedRectangle(area, transportCornerRadius);
    g.setColour(isLightScheme() ? grid : displayOutline);
    g.drawRoundedRectangle(area, transportCornerRadius, 1.0f);
}

inline void styleStatus(juce::Label& label)
{
    label.setBorderSize({});
    label.setColour(juce::Label::textColourId, secondary);
    label.setFont(juce::FontOptions(13.0f));
    label.setJustificationType(juce::Justification::centred);
    label.setMinimumHorizontalScale(0.85f);
}
}

class AudioToolWindow final : public juce::DialogWindow
{
public:
    AudioToolWindow(const juce::String& title, juce::Component& owner, std::unique_ptr<juce::Component> view)
        : juce::DialogWindow(tr(title), panel, true, true,
                             juce::Component::getApproximateScaleFactorForComponent(&owner)),
          sourceTitle(title)
    {
        setUsingNativeTitleBar(true);
        setContentOwned(view.release(), true);
    }

    void openCentredOn(juce::Component& owner)
    {
        setName(tr(sourceTitle));
        refreshUiTranslations(*this);
        centreAroundComponent(&owner, getWidth(), getHeight());
        enterModalState(true);
    }

    void closeButtonPressed() override
    {
        exitModalState(0);
        setVisible(false);
        if (onClose) onClose();
    }

    std::function<void()> onClose;

private:
    const juce::String sourceTitle;
};
}
