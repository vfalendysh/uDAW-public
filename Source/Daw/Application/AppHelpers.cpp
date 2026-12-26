#include "AppHelpers.h"
#include "../TimelineControls.h"

namespace studio::app
{
int restoredTrackHeight(int saved, bool legacyCompactLayout, bool master)
{
    if (saved <= 0 || (legacyCompactLayout && saved == 50))
        return collapsedTrackHeight;
    // Preserve the view chosen by projects saved with the earlier lane sizes.
    if (saved == 50 || saved == 62) return compactTrackHeight;
    if (saved == 86 || saved == 92) return collapsedTrackHeight;
    if (saved == 195 || saved == 208 || saved == 214 || saved == 218 ||
        (!master && (saved == 224 || saved == 232 || saved == 238 || saved == 242)))
        return master ? minimumExpandedTrackHeight : minimumInsertRackTrackHeight;
    if (saved == superCompactTrackHeight) return superCompactTrackHeight;
    if (legacyCompactLayout && saved == (master ? 110 : 127))
        return master ? minimumExpandedTrackHeight : defaultExpandedTrackHeight;
    if (!master && saved >= minimumExpandedTrackHeight && saved < minimumInsertRackTrackHeight)
        return minimumInsertRackTrackHeight;
    return juce::jlimit(compactTrackHeight, maximumTrackHeight, saved);
}

int nextTrackViewHeight(int current, bool returning, int largeHeight)
{
    if (current <= superCompactTrackHeight) return compactTrackHeight;
    if (current >= minimumExpandedTrackHeight) return collapsedTrackHeight;
    if (current < collapsedTrackHeight) return returning ? collapsedTrackHeight : superCompactTrackHeight;
    return returning ? compactTrackHeight : largeHeight;
}

bool returnsFromTrackViewExtreme(int previous, int next)
{
    if (next > superCompactTrackHeight && next < collapsedTrackHeight)
        return previous <= superCompactTrackHeight;
    return next >= collapsedTrackHeight && next < minimumExpandedTrackHeight && previous >= minimumExpandedTrackHeight;
}

int boundedTrackHeight(int requested)
{
    if (requested <= (superCompactTrackHeight + compactTrackHeight) / 2) return superCompactTrackHeight;
    return juce::jlimit(compactTrackHeight, maximumTrackHeight, requested);
}

juce::String windowTitle(const juce::String& project)
{
    auto* app = juce::JUCEApplication::getInstance();
    return app->getApplicationName() + " " + app->getApplicationVersion() + " | " + project;
}
}
