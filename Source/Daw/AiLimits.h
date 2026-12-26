#pragma once

#include <juce_core/juce_core.h>

namespace ai
{
juce::String limitMessage(const juce::String& body, const juce::StringPairArray& headers);
}
