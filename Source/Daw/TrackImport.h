#pragma once

#include "Session.h"

namespace studio
{
enum class ImportReference { skip, include, map };

struct TrackImportChoice
{
    ImportReference action = ImportReference::skip;
    juce::Uuid mapped{juce::Uuid::null()};
};

struct TrackImportOptions
{
    std::vector<juce::Uuid> selected;
    std::map<juce::Uuid, TrackImportChoice> choices;
    bool includeDependencies = false, sharedReturns = false, launcher = true, vca = true;
};

struct TrackImportDependency
{
    juce::Uuid id{juce::Uuid::null()};
    juce::String name;
    juce::StringArray uses;
    bool needsBus = false, needsAudioKey = false, canMap = false, missing = false;
    TrackImportChoice choice;
};

struct TrackImportCatalog
{
    Arrangement project;
    juce::File file;
    juce::String stamp, title;
    juce::Time modified;
    int64_t bytes = 0;
    std::array<juce::StringArray, 64> media;
    std::array<int, 64> launcherCells {};
};

struct TrackImportPlan
{
    std::vector<juce::Uuid> tracks;
    std::vector<TrackImportDependency> dependencies;
    std::map<juce::Uuid, juce::Uuid> mapped;
    juce::StringArray warnings;
    bool sharedReturns = false, launcher = true, vca = true;
};

struct TrackImportResult
{
    Arrangement arrangement;
    std::vector<juce::Uuid> inserted;
    juce::StringArray warnings;
    uint64_t revision = 0;
    double rate = 0;
};

TrackImportPlan planTrackImport(const Arrangement& source, const Arrangement& destination, const TrackImportOptions&);
bool trackImportCompatible(const TrackImportDependency&, const Track&);
juce::String prepareTrackImport(TrackImportResult&, const TrackImportCatalog&, const Arrangement& destination,
                               const TrackImportPlan&, double rate);
}
