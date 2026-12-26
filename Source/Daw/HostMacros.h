#pragma once

#include "AutomationTargets.h"
#include "MidiSurface.h"
#include <span>

struct Track;

namespace studio
{
enum class HostMacroCurve { linear, smooth, exponential };

struct HostMacroAssignment
{
    AutomationTargetId target;
    juce::String name;
    float low = 0, high = 1, anchor = .5f;
    bool reverse = false;
    HostMacroCurve curve = HostMacroCurve::linear;

    bool valid() const;
    float offset(float value) const noexcept;
    bool operator==(const HostMacroAssignment&) const = default;
};

struct HostMacro
{
    static constexpr size_t maxAssignments = 8;
    juce::String name;
    float value = .5f;
    bool bypass = false;
    std::optional<SurfaceKey> midi;
    std::vector<HostMacroAssignment> assignments;
    bool valid() const;
    bool operator==(const HostMacro&) const = default;
};

struct HostMacroBank
{
    static constexpr size_t count = 4;
    std::array<HostMacro, count> controls;
    bool valid() const;
    bool operator==(const HostMacroBank&) const = default;
};

inline constexpr std::array hostMixerTargets{AutomationParameter::gain, AutomationParameter::balance,
    AutomationParameter::tone, AutomationParameter::compression, AutomationParameter::reverb};

bool sameHostMacroTarget(const AutomationTargetId&, const AutomationTargetId&);
void limitHostMacrosToPatch(Track&);
void remapLocalHostMacros(Track&, const Track& source);

juce::var encodeHostMacros(const HostMacroBank&);
std::optional<HostMacroBank> decodeHostMacros(const juce::var&);

struct HostMacroParameterOffset
{
    const juce::String* parameter;
    float amount;
    int position;
};
}
