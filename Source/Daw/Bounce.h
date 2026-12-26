#pragma once

#include "Session.h"

namespace studio
{
double channelPrerollSeconds(const Track&);
}

struct InstrumentBounce
{
    Arrangement renderProject;
    std::shared_ptr<AudioSource> source;
    juce::Uuid instrument {juce::Uuid::null()};
    std::vector<juce::Uuid> mergedTracks;
    juce::Uuid outputGroup {juce::Uuid::null()};
    juce::String error, rangeName;
    juce::File outputFile;
    std::vector<std::pair<std::shared_ptr<PluginRuntime>, uint64_t>> pluginVersions;
    double rate = 48000;
    int64_t firstFrame = 0;
    int frameCount = 0, channels = 2;
    int64_t preroll = 0;
    uint64_t revision = 0;
    bool muteSource = true, exportOnly = false;
    std::atomic<bool> cancelled {false}, ready {false};

    void render();
    juce::String writeWav(const AudioSource&) const;
};
