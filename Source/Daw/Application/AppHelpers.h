#pragma once

#include <juce_core/juce_core.h>

namespace studio::app
{
int restoredTrackHeight(int saved, bool legacyCompactLayout, bool master = false);
int nextTrackViewHeight(int current, bool returning, int largeHeight);
bool returnsFromTrackViewExtreme(int previous, int next);
int boundedTrackHeight(int requested);
juce::String windowTitle(const juce::String& project);
}
