#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace studio::app
{
template <typename Control>
Control* findSettingsControl(juce::Component& owner, const juce::String& title = {})
{
    for (auto* child : owner.getChildren())
    {
        if (auto* control = dynamic_cast<Control*>(child); control && (title.isEmpty() || child->getTitle() == title))
            return control;
        if (auto* control = findSettingsControl<Control>(*child, title))
            return control;
    }
    return nullptr;
}

inline juce::Slider* findSlider(juce::Component& strip, const juce::String& title)
{
    for (auto* child : strip.getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(child); slider != nullptr && slider->getTitle() == title)
            return slider;
    return nullptr;
}
}
