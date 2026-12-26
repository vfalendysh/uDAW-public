#include "HostModulation.h"
#include "HostMacros.h"
#include "Session.h"

namespace studio
{
HostModulationSource::HostModulationSource() { curve.fill(.5f); }

bool HostModulationSource::valid() const
{
    if (id.isNull() || name.length() > 48 || kind < HostModulationKind::lfo || kind > HostModulationKind::follower ||
        reset < HostModulationReset::project || reset > HostModulationReset::section || period >= hostModulationPeriods.size() ||
        !(attackMs >= 1 && attackMs <= 250) || !(releaseMs >= 1 && releaseMs <= 1000) || assignments.size() > maxTargets ||
        !std::all_of(curve.begin(), curve.end(), [](float value) { return value >= 0 && value <= 1; })) return false;
    for (auto item = assignments.begin(); item != assignments.end(); ++item)
    {
        const HostMacroAssignment targetCheck{item->target, item->label};
        if (!targetCheck.valid() || !(item->depth >= -1 && item->depth <= 1) ||
            std::any_of(assignments.begin(), item, [&](const auto& other) { return sameHostMacroTarget(item->target, other.target); }))
            return false;
    }
    return true;
}

bool HostModulationGraph::valid() const
{
    if (sources.size() > maxSources) return false;
    for (auto source = sources.begin(); source != sources.end(); ++source)
        if (!source->valid() || std::any_of(sources.begin(), source, [&](const auto& other) { return source->id == other.id; })) return false;
    return true;
}

float hostCurveAt(const HostModulationCurve& curve, double phase, bool looping)
{
    phase = looping ? phase - std::floor(phase) : std::clamp(phase, 0., 1.);
    const auto node = phase * (looping ? curve.size() : curve.size() - 1);
    const auto first = std::min(static_cast<size_t>(node), curve.size() - 1);
    const auto next = looping ? (first + 1) % curve.size() : std::min(first + 1, curve.size() - 1);
    return std::lerp(curve[first], curve[next], static_cast<float>(node - first));
}

float syncedHostModulation(const HostModulationSource& source, const TempoMap& timing, double seconds)
{
    const auto local = timing.atTime(std::max(0., seconds));
    const auto elapsed = local.quartersAt(std::max(0., seconds)) +
        (source.reset == HostModulationReset::section ? 0 : local.quarter);
    const auto looping = source.kind == HostModulationKind::lfo;
    const auto value = hostCurveAt(source.curve, elapsed / hostModulationPeriods[source.period], looping);
    return looping ? 2 * value - 1 : value;
}

float followHostPeak(float current, float peak, float attack, float release) noexcept
{
    const auto desired = std::min(1.f, peak);
    return std::lerp(current, desired, desired > current ? attack : release);
}

bool hostModulationNativeTarget(const Track& track, AutomationParameter field)
{
    if (field == AutomationParameter::gain || field == AutomationParameter::balance) return true;
    if (track.frozen || !track.mix.effectsEnabled) return false;
    if (field == AutomationParameter::tone) return !track.mix.graphicEq.enabled;
    if (field == AutomationParameter::compression) return track.mix.dynamics.usesQuickCompression();
    return field == AutomationParameter::reverb;
}

float hostFollowerCoefficient(float milliseconds, double sampleRate) noexcept
{
    return static_cast<float>(-std::expm1(-1000 / (milliseconds * sampleRate)));
}
}
