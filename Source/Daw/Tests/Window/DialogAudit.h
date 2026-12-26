#pragma once

#include "../../Session.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace studio::app
{
struct DialogAudit
{
    Session& session;
    Arrangement project;
    juce::File folder, output;
    juce::String scheme;
    juce::OutputStream& report;
    int captured = 0, errors = 0;

    void capture(const juce::String&, juce::Component&);
    void snapshot(const juce::String&, juce::Component&);
};

void captureProjects(DialogAudit&);
void captureTracks(DialogAudit&);
void captureMidi(DialogAudit&);
void captureAudio(DialogAudit&);
void captureUpdates(DialogAudit&);
void captureRandomizer(DialogAudit&);
void captureCleanup(DialogAudit&);
void captureLauncherReview(DialogAudit&);
bool testDialogThemes();
}
