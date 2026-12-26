#pragma once

namespace studio::app
{
bool consoleIsOpen(const std::unique_ptr<juce::DocumentWindow>&);
void layoutIntegratedConsole(const std::unique_ptr<juce::DocumentWindow>&, juce::Rectangle<int>);
}
