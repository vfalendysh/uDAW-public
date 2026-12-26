#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace studio::app
{
#if JUCE_WINDOWS
bool checkForUpdatesAtStartup();
bool saveCheckForUpdatesAtStartup(bool enabled);
void startBackgroundUpdateCheck(const juce::String& language);
void showSoftwareUpdates(juce::Component& owner, const juce::String& language);
#if defined(UDAW_ENABLE_TESTS)
bool testSoftwareUpdatesLayout(const juce::String& variant = {});
#endif
#endif
}
