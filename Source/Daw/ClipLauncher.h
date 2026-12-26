#pragma once

#include "Session.h"
#include <variant>

namespace studio
{
struct LauncherAudio
{
    Clip clip;
    juce::Uuid assetId;
    juce::String assetName, assetFile;
    juce::File external;
    double rate = 0;
    int frames = 0;
    bool diskBacked = false;
};

using LauncherSource = std::variant<LauncherAudio, MidiClip>;

struct LauncherCell
{
    juce::Uuid id, track;
    juce::Uuid source {juce::Uuid::null()};
    juce::String name;
    bool loop = true;
};

struct LauncherScene
{
    juce::Uuid id;
    juce::String name;
    std::vector<LauncherCell> cells;
};

struct ClipLauncherGrid
{
    static constexpr int schemaVersion = 1;
    static constexpr size_t maxScenes = 32, maxSources = 512;
    std::vector<LauncherScene> scenes;
    std::map<juce::Uuid, std::shared_ptr<const LauncherSource>> sources;
};

const LauncherScene* findLauncherScene(const ClipLauncherGrid&, const juce::Uuid&);
const LauncherCell* findLauncherCell(const LauncherScene&, const juce::Uuid& track);
const LauncherSource* findLauncherSource(const ClipLauncherGrid&, const LauncherCell&);
bool launcherSourceAvailable(const LauncherSource&);
bool launcherTrackAccepts(const Track&, bool midi);
void removeLauncherTrack(Arrangement&, const juce::Uuid&);
LauncherAudio makeLauncherAudio(Clip);
void normalizeLauncherMidi(MidiClip&);
juce::String assignLauncherSource(ClipLauncherGrid&, LauncherScene&, const juce::Uuid& track,
                                  LauncherSource, const juce::String& label, bool& changed);

template <typename Visitor>
void visitLauncherAudioAssets(const Arrangement& project, const Visitor& visit)
{
    if (project.clipLauncher)
        for (const auto& [id, source] : project.clipLauncher->sources)
            if (const auto* audio = std::get_if<LauncherAudio>(source.get()); audio && audio->clip.source)
                visit(audio->clip.source);
}
}
