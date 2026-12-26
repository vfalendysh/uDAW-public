#pragma once

#include "ControlStyle.h"

namespace studio
{
inline void refreshThemeColours(juce::Component& root, const InterfaceColours& previous)
{
    const auto& current = interfaceColours;
    using PaletteColour = juce::Colour InterfaceColours::*;
    constexpr std::array<PaletteColour, 13> palette {
        &InterfaceColours::foreground, &InterfaceColours::secondary, &InterfaceColours::background,
        &InterfaceColours::panel, &InterfaceColours::grid, &InterfaceColours::accent,
        &InterfaceColours::active, &InterfaceColours::transportActive, &InterfaceColours::alert,
        &InterfaceColours::masterPanel, &InterfaceColours::masterBackground, &InterfaceColours::masterDivider, &InterfaceColours::masterTint
    };
    const std::array pairs {
        std::pair{previous.panel.brighter(0.18f), current.panel.brighter(0.18f)},
        std::pair{previous.grid.brighter(0.15f), current.grid.brighter(0.15f)},
        std::pair{previous.grid.brighter(0.55f), current.grid.brighter(0.55f)},
        std::pair{previous.background.darker(0.15f), current.background.darker(0.15f)}
    };
    constexpr std::array colourIds {
        static_cast<int>(juce::Label::textColourId), static_cast<int>(juce::Label::textWhenEditingColourId),
        static_cast<int>(juce::Label::backgroundColourId), static_cast<int>(juce::Label::backgroundWhenEditingColourId),
        static_cast<int>(juce::Label::outlineColourId), static_cast<int>(juce::Label::outlineWhenEditingColourId),
        static_cast<int>(juce::TextButton::buttonColourId), static_cast<int>(juce::TextButton::buttonOnColourId),
        static_cast<int>(juce::TextButton::textColourOffId), static_cast<int>(juce::TextButton::textColourOnId),
        static_cast<int>(juce::ToggleButton::textColourId), static_cast<int>(juce::ToggleButton::tickColourId),
        static_cast<int>(juce::TextEditor::backgroundColourId), static_cast<int>(juce::TextEditor::textColourId),
        static_cast<int>(juce::TextEditor::outlineColourId), static_cast<int>(juce::TextEditor::focusedOutlineColourId),
        static_cast<int>(juce::ComboBox::backgroundColourId), static_cast<int>(juce::ComboBox::textColourId),
        static_cast<int>(juce::ComboBox::outlineColourId), static_cast<int>(juce::ListBox::backgroundColourId),
        static_cast<int>(juce::Slider::backgroundColourId), static_cast<int>(juce::Slider::trackColourId),
        static_cast<int>(juce::ScrollBar::backgroundColourId), static_cast<int>(juce::ScrollBar::thumbColourId),
        static_cast<int>(juce::TooltipWindow::backgroundColourId), static_cast<int>(juce::TooltipWindow::textColourId),
        static_cast<int>(juce::TooltipWindow::outlineColourId),
        static_cast<int>(juce::ProgressBar::backgroundColourId), static_cast<int>(juce::ProgressBar::foregroundColourId)
    };
    const auto remap = [&](juce::Colour colour) {
        const auto opaque = colour.withAlpha(1.0f);
        for (const auto field : palette)
            if (opaque == previous.*field) return (current.*field).withAlpha(colour.getAlpha());
        for (const auto& [from, to] : pairs)
            if (opaque == from) return to.withAlpha(colour.getAlpha());
        return colour;
    };
    const auto visit = [&](const auto& self, juce::Component& component) -> void {
        for (const auto id : colourIds)
            if (component.isColourSpecified(id))
            {
                const auto colour = component.findColour(id, false);
                const auto updated = remap(colour);
                if (updated != colour) component.setColour(id, updated);
            }
        if (component.getCachedComponentImage() != nullptr) component.repaint();
        for (int i = 0; i < component.getNumChildComponents(); ++i)
            self(self, *component.getChildComponent(i));
    };
    visit(visit, root);
}
}
