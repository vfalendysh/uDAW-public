#pragma once

#include "AutomationTargets.h"
#include <array>
#include <cstddef>
#include <span>

struct TempoMap;
struct Track;

namespace studio
{
enum class HostModulationKind { lfo, envelope, follower };
enum class HostModulationReset { project, section };

inline constexpr std::array hostModulationPeriods{.25, .5, 1., 2., 4., 8., 16., 32.};
inline constexpr size_t hostModulationNodes = 32;
using HostModulationCurve = std::array<float, hostModulationNodes>;

struct HostModulationAssignment
{
    AutomationTargetId target;
    juce::String label;
    float depth = 0;
    bool operator==(const HostModulationAssignment&) const = default;
};

struct HostModulationSource
{
    static constexpr size_t maxTargets = 8;
    juce::Uuid id;
    juce::String name;
    HostModulationKind kind = HostModulationKind::lfo;
    HostModulationReset reset = HostModulationReset::project;
    size_t period = 4;
    bool bypass = false;
    juce::Uuid followerChannel{juce::Uuid::null()};
    float attackMs = 10, releaseMs = 100;
    HostModulationCurve curve;
    std::vector<HostModulationAssignment> assignments;

    HostModulationSource();
    bool valid() const;
    bool operator==(const HostModulationSource&) const = default;
};

struct HostModulationGraph
{
    static constexpr size_t maxSources = 16;
    std::vector<HostModulationSource> sources;
    bool valid() const;
    bool operator==(const HostModulationGraph&) const = default;
};

float hostCurveAt(const HostModulationCurve&, double phase, bool looping);
float syncedHostModulation(const HostModulationSource&, const TempoMap&, double seconds);
float followHostPeak(float current, float peak, float attack, float release) noexcept;
float hostFollowerCoefficient(float milliseconds, double sampleRate) noexcept;
bool hostModulationNativeTarget(const Track&, AutomationParameter);

juce::var encodeHostModulation(const HostModulationGraph&);
std::optional<HostModulationGraph> decodeHostModulation(const juce::var&);
}
