#pragma once

#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

struct Arrangement;
struct HardwareOutputLayout;

namespace studio
{
inline constexpr float monitorDimGain = 0.1f;

struct MonitorControls
{
    bool mute = false, dim = false, mono = false;
};

struct MonitorDestinationChoice
{
    juce::String device;
    int firstChannel = -1; // -1 follows the normal Main output.
};

struct MonitorRoute
{
    int source = -1, output = -1; // Packed hardware positions.
    bool stereo = false, fallback = false;
};

struct MonitorSnapshot
{
    MonitorControls controls;
    MonitorDestinationChoice requested;
    juce::String device;
    int effectivePair = -1;
    bool available = false, stereo = false, fallback = false, advanced = false;
    std::optional<bool> reference;
    std::vector<int> pairs;
};

MonitorRoute resolveMonitorRoute(const Arrangement&, const HardwareOutputLayout&, int channels,
                                 bool separateClick, const MonitorDestinationChoice&);
bool isSpareHardwareOutput(const Arrangement&, const HardwareOutputLayout&, int channels, bool separateClick,
                           const MonitorDestinationChoice&, int physicalPair);
}
