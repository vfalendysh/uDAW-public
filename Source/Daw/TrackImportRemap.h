#pragma once

#include "TrackImport.h"
#include "AutomationTargets.h"

namespace studio
{
struct TrackImportIds
{
    std::map<juce::Uuid, juce::Uuid> tracks, audio, launcher, clipGroups, editGroups, midi, patternLinks;
    std::map<std::pair<juce::Uuid, juce::Uuid>, juce::Uuid> slots;
    juce::Uuid importedTrack(const juce::Uuid&) const;
    std::optional<AutomationTargetId> target(const Arrangement&, const AutomationTargetId&) const;
};

void importTrackLauncher(const Arrangement&, TrackImportResult&, TrackImportIds&, bool enabled);
void importTrackVcas(const Arrangement&, TrackImportResult&, const TrackImportIds&, bool enabled);
void importTrackModulation(const Arrangement&, TrackImportResult&, const TrackImportIds&);
}
