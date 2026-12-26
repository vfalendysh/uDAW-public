#pragma once

#include "PluginHost.h"

namespace studio::preflight
{
bool check(const PluginSlot&, const juce::PluginDescription&, double rate, juce::String& error,
           const std::atomic<bool>* cancelled = nullptr);
void warm(const PluginSlot&, double rate, const std::atomic<bool>* cancelled = nullptr);
int run(const juce::StringArray&);
#if defined(UDAW_ENABLE_TESTS)
bool exercise();
#endif
}
