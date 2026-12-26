#pragma once

#include "UiLanguage.h"
#include <array>
#include <cmath>

namespace studio
{
struct InterfaceColours
{
    InterfaceColours(juce::uint32 backgroundColour, juce::uint32 panelColour, juce::uint32 gridColour,
                     juce::uint32 accentColour, juce::uint32 activeColour, juce::uint32 transportColour,
                     float gamma, float saturation, float greenShift = 0, bool lightMode = false,
                     juce::uint32 foregroundColour = 0xffe7ebf1, juce::uint32 secondaryColour = 0xffaab6c7,
                     juce::uint32 alertColour = 0xffff756f)
        : background(backgroundColour), panel(panelColour), grid(gridColour), accent(accentColour),
          active(activeColour), transportActive(transportColour),
          foreground(foregroundColour), secondary(secondaryColour), alert(alertColour),
          masterPanel(lightMode ? panel.interpolatedWith(accent, 0.12f) : juce::Colour(0xff24334a)),
          masterBackground(lightMode ? background.interpolatedWith(accent, 0.08f) : juce::Colour(0xff172235)),
          masterDivider(lightMode ? grid.interpolatedWith(accent, 0.45f) : juce::Colour(0xff6c91bb)),
          masterTint(lightMode ? panel.interpolatedWith(accent, 0.31f) : juce::Colour(0xff456382)),
          trackGamma(gamma), trackSaturation(saturation), trackGreenShift(greenShift), light(lightMode) {}

    juce::Colour background, panel, grid, accent, active, transportActive;
    juce::Colour foreground, secondary, alert, masterPanel, masterBackground, masterDivider, masterTint;
    float trackGamma, trackSaturation, trackGreenShift;
    bool light;
};

inline const std::array colourPalettes {
    InterfaceColours {0xff141820, 0xff1d2430, 0xff343c4a, 0xff6ce1c8, 0xff28685f, 0xff205951, 0.91f, 1.10f},
    InterfaceColours {0xff0b1829, 0xff132843, 0xff345778, 0xff66c9ff, 0xff245d88, 0xff214e72, 0.76f, 1.28f},
    InterfaceColours {0xff1b1329, 0xff2f2048, 0xff604983, 0xffd9a4ff, 0xff65418c, 0xff513277, 0.80f, 1.36f},
    InterfaceColours {0xff080b10, 0xff151a23, 0xff768296, 0xffffe08a, 0xff6c4e20, 0xff5c461b, 0.61f, 1.48f},
    InterfaceColours {0xff111927, 0xff232c3e, 0xff4b5c74, 0xff81d7ff, 0xff286786, 0xff245775, 0.55f, 1.55f},
    InterfaceColours {0xff121811, 0xff242d22, 0xff4e6047, 0xffc8ff57, 0xff527130, 0xff405923, 0.51f, 1.63f, 0.085f},
    InterfaceColours {0xfff9fafb, 0xffe6ebf0, 0xff8c9aaa, 0xff164e9c, 0xffbed8f3, 0xffc0d7f5, 0.62f, 0.95f, 0, true,
                      0xff172536, 0xff42536a, 0xffae2535},
    InterfaceColours {0xfffaf7ee, 0xffede4d5, 0xffa78f78, 0xff82452d, 0xffeac6ad, 0xffefd3bf, 0.70f, 0.84f, 0, true,
                      0xff32271c, 0xff5f4d3a, 0xffa52b32},
    InterfaceColours {0xffedf2f2, 0xffdde7e6, 0xff869b9e, 0xff135f62, 0xffadd7d2, 0xffb7dbd6, 0.66f, 0.82f, 0, true,
                      0xff162e32, 0xff3d565a, 0xff9a3036}
};
inline InterfaceColours interfaceColours = colourPalettes.front();
inline const auto& background = interfaceColours.background;
inline const auto& panel = interfaceColours.panel;
inline const auto& grid = interfaceColours.grid;
inline const auto& accent = interfaceColours.accent;
inline const auto& text = interfaceColours.foreground;
inline const auto& secondary = interfaceColours.secondary;
inline const auto& red = interfaceColours.alert;
inline const auto& masterPanel = interfaceColours.masterPanel;
inline const auto& masterBackground = interfaceColours.masterBackground;
inline const auto& masterDivider = interfaceColours.masterDivider;
inline const auto& masterTint = interfaceColours.masterTint;

inline bool isLightScheme() { return interfaceColours.light; }
inline juce::Colour tintedSurface(juce::Colour tint, float amount)
{
    return isLightScheme() ? background.interpolatedWith(tint, amount) : tint;
}
inline constexpr int leftPanelPadding = 12, trackBadgeSize = 38;
inline constexpr int pluginActionSize = 36;
inline constexpr int channelTitleHeight = 21, channelButtonSize = 20, channelButtonGap = 1;
inline constexpr float transportCornerRadius = 6.0f;

inline juce::Colour drawChannelButtonFace(juce::Graphics& g, juce::Rectangle<int> bounds, bool on, bool enabled,
                                          bool hovered, bool pressed, juce::Colour onColour)
{
    auto fill = on ? onColour : panel.brighter(0.18f);
    if (hovered || pressed)
        fill = fill.brighter(pressed ? 0.34f : 0.19f);
    g.setColour(fill.withMultipliedAlpha(enabled ? 1.0f : 0.55f));
    g.fillRoundedRectangle(bounds.toFloat().reduced(0.5f), 4);
    return fill;
}

struct SettingsGrid
{
    static constexpr int padding = leftPanelPadding, rowHeight = 24, labelWidth = 180, checkboxInset = 4;

    static void styleLabel(juce::Label& label, const juce::String& caption)
    {
        label.setColour(juce::Label::textColourId, text);
        label.setBorderSize({0, checkboxInset, 0, 0});
        label.setJustificationType(juce::Justification::centredLeft);
        setUiCaption(label, caption);
    }

    static juce::Rectangle<int> nextRow(juce::Rectangle<int>& rows, int height = rowHeight)
    {
        const auto row = rows.removeFromTop(height);
        rows.removeFromTop(padding);
        return row;
    }

    static juce::Rectangle<int> fieldBounds(juce::Rectangle<int> row, juce::Label& label)
    {
        label.setBounds(row.removeFromLeft(labelWidth));
        return row.withTrimmedLeft(padding);
    }
};

inline void styleChannelTitle(juce::Label& label)
{
    label.setColour(juce::Label::textColourId, text);
    label.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    label.setBorderSize(juce::BorderSize<int>(0));
}

inline juce::Colour gradeTrackColour(float hue, float saturation, float brightness)
{
    const auto green = juce::jlimit(0.0f, 1.0f, 1.0f - std::abs(hue - 0.32f) / 0.12f);
    return juce::Colour::fromHSV(hue - green * interfaceColours.trackGreenShift,
                                std::min(1.0f, saturation * interfaceColours.trackSaturation),
                                std::pow(brightness, interfaceColours.trackGamma), 1.0f);
}

inline juce::Colour trackColour(int index)
{
    return gradeTrackColour(std::fmod(0.49f + 0.17f * index, 1.0f), 0.52f, 0.40f);
}

inline juce::Colour paletteColour(int preset)
{
    constexpr std::array<float, 8> hues {0.985f, 0.063f, 0.13f, 0.32f, 0.48f, 0.60f, 0.723f, 0.855f};
    constexpr std::array<float, 8> saturation {0.78f, 0.68f, 0.60f, 0.50f, 0.38f, 0.30f, 0.23f, 0.14f};
    constexpr std::array<float, 8> brightness {0.29f, 0.35f, 0.41f, 0.47f, 0.53f, 0.58f, 0.63f, 0.68f};
    const auto shade = static_cast<size_t>(preset / 8);
    return gradeTrackColour(hues[static_cast<size_t>(preset % 8)], saturation[shade], brightness[shade]);
}

inline void styleButton(juce::TextButton& button)
{
    setUiCaption(button, button.getButtonText());
    button.setColour(juce::TextButton::buttonColourId, panel.brighter(0.18f));
    button.setColour(juce::TextButton::buttonOnColourId, interfaceColours.active);
    button.setColour(juce::TextButton::textColourOffId, text);
    button.setWantsKeyboardFocus(false);
}
}
