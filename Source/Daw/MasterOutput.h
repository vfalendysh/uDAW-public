#pragma once

#include "Mixer.h"
#include "PlayheadStyle.h"
#include "TimelineControls.h"
#include <thread>

namespace studio
{
class MasterOutputView final : public juce::Component
{
public:
    MasterOutputView();
    ~MasterOutputView() override;

    void clear();
    void refresh(Session&, uint64_t pluginChanges);
   #if defined(UDAW_ENABLE_TESTS)
    static bool testPreviewScheduling();
   #endif
    void setTimeline(double scale, int scroll, int width, TempoMap, bool gridOverTracks);
    void setPosition(double, PlayheadAppearance = {});
    void setColourPreset(int);
    void setSmallTrackIcon(bool enabled);
    double duration() const { return waveform.duration; }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isLeftButtonDown() && selected) selected();
    }

    std::function<void()> waveformChanged, selected;

private:
    struct RenderJob
    {
        // Slots stay in the same arrangement until the worker has joined.
        struct Device
        {
            PluginSlot* slot;
            std::weak_ptr<PluginRuntime> source;
            bool instrument, warn;
        };
        void collect(Track&);
        bool cloneNext();
        bool releaseNext();

        Arrangement project;
        std::vector<Device> devices;
        size_t prepared = 0;
        StereoWaveform waveform;
        double rate = 48000;
        bool partial = false, failed = false, retiring = false;
        std::atomic<bool> cancelled {false}, done {false};
    };

    void refreshAt(Session&, uint64_t pluginChanges, uint32_t now, bool interacting);
    void finishRender();
    void drawWave(juce::Graphics&, juce::Rectangle<int>, size_t channel) const;

    std::unique_ptr<RenderJob> job;
    std::thread worker;
    StereoWaveform waveform;
    // Cache only the displayed resolution. Horizontal panning reuses overlapping columns.
    struct Column { int sourceX = -1; float low = 0, high = 0; };
    mutable std::array<std::vector<Column>, 2> columns;
    uint64_t revision = 0, pluginRevision = 0;
    uint32_t changedAt = 0;
    double rate = 0, scale = 100, position = 0;
    PlayheadAppearance playheadAppearance;
    TempoDisplay timing;
    int scroll = 0, width = 0, colourPreset = -1;
    bool refreshing = false, pending = false, incomplete = false, failed = false;
    bool gridOverTracks = true, smallTrackIcon = false;
};
}
