#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <optional>
#include <vector>

struct Arrangement;

namespace studio
{
inline constexpr const char* hardwareOfflineMessage =
    "Print the hardware insert in real time, then bypass it before offline rendering.";
bool requiresHardwarePrint(const Arrangement&);
inline constexpr int hardwareMaximumDelay = 8192;
inline constexpr int hardwareProfileLimit = 16;
inline constexpr float hardwareProbeLevel = 0.015f;
inline constexpr float hardwareSendLevel = 0.25f;

struct HardwareProfile
{
    int rate = 0, buffer = 0, frames = 0;
    bool valid() const;
    bool matches(int sampleRate, int bufferFrames) const { return rate == sampleRate && buffer == bufferFrames; }
    bool operator==(const HardwareProfile&) const = default;
};

struct HardwareInsertSettings
{
    juce::Uuid track = juce::Uuid::null();
    juce::String device;
    int send = -1, input = -1; // Physical zero-based first channels.
    bool enabled = false;
    std::vector<HardwareProfile> profiles;
    bool valid() const;
    bool operator==(const HardwareInsertSettings&) const = default;
};

enum class HardwareStatus { unset, missing, unverified, ready, armed, calibrating, printing, printReady, fault };
enum class HardwareFault { none, transport, device, occupied, capture, signal, callback, project };

struct HardwareInsertSnapshot
{
    HardwareInsertSettings settings;
    HardwareStatus status = HardwareStatus::unset;
    HardwareFault fault = HardwareFault::none;
    juce::String device;
    std::vector<int> outputs, inputs; // Available physical stereo pairs.
    int rate = 0, buffer = 0, latency = 0;
};

struct HardwareProbe
{
    static constexpr int laneSpacing = 61, patternLength = 17;
    static constexpr int spacing = hardwareMaximumDelay + 2 * laneSpacing + patternLength;
    static constexpr int length = 3 * spacing;
    explicit HardwareProbe(HardwareProfile profile);
    static float sample(int lane, int frame);
    std::optional<int> measure() const;
    HardwareProfile profile;
    juce::AudioBuffer<float> returns;
    int frames = 0; // Published under the Session lock.
};
}
