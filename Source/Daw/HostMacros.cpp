#include "HostMacros.h"
#include "Session.h"

namespace studio
{
namespace
{
bool normalized(float value) { return value >= 0 && value <= 1; }

float shape(float value, HostMacroCurve curve)
{
    switch (curve)
    {
        case HostMacroCurve::smooth: return value * value * (3.f - 2.f * value);
        case HostMacroCurve::exponential: return value * value;
        default: return value;
    }
}
}

bool sameHostMacroTarget(const AutomationTargetId& a, const AutomationTargetId& b)
{
    return a.kind == b.kind && a.parameter == b.parameter &&
        (a.kind == AutomationTargetKind::device ? a.slot == b.slot : a.channel == b.channel);
}

bool HostMacroAssignment::valid() const
{
    if (target.parameter.isEmpty() || target.parameter.length() > 160 || name.length() > 160 ||
        !normalized(low) || !normalized(high) || low > high || !normalized(anchor) ||
        curve < HostMacroCurve::linear || curve > HostMacroCurve::exponential)
        return false;
    if (target.kind == AutomationTargetKind::device) return !target.slot.isNull();
    return target.kind == AutomationTargetKind::mixer && target.slot.isNull() &&
        std::any_of(hostMixerTargets.begin(), hostMixerTargets.end(), [&](AutomationParameter field) {
            return target.parameter == automationFields[static_cast<size_t>(field)].property;
        });
}

float HostMacroAssignment::offset(float value) const noexcept
{
    const auto direction = reverse ? -1.f : 1.f;
    return (high - low) * direction * (shape(value, curve) - shape(anchor, curve));
}

bool HostMacro::valid() const
{
    if (name.length() > 48 || !normalized(value) || assignments.size() > maxAssignments ||
        (midi && (!midi->valid() || midi->note || (midi->pitch && midi->number != 0)))) return false;
    for (auto item = assignments.begin(); item != assignments.end(); ++item)
        if (!item->valid() || std::any_of(assignments.begin(), item, [&](const auto& previous) {
                return sameHostMacroTarget(previous.target, item->target);
            })) return false;
    return true;
}

bool HostMacroBank::valid() const
{
    return std::all_of(controls.begin(), controls.end(), [](const HostMacro& macro) { return macro.valid(); });
}

void limitHostMacrosToPatch(Track& track)
{
    if (!track.hostMacros) return;
    for (auto& macro : track.hostMacros->controls)
    {
        macro.midi.reset();
        std::erase_if(macro.assignments, [&](const HostMacroAssignment& mapping) {
            if (mapping.target.channel != track.id) return true;
            if (mapping.target.kind != AutomationTargetKind::device) return false;
            return !(track.instrument && track.instrument->id == mapping.target.slot) &&
                std::none_of(track.plugins.begin(), track.plugins.end(), [&](const PluginSlot& slot) {
                    return slot.id == mapping.target.slot;
                });
        });
    }
}

void remapLocalHostMacros(Track& target, const Track& source)
{
    if (!target.hostMacros) return;
    for (auto& macro : target.hostMacros->controls)
        for (auto& mapping : macro.assignments)
        {
            if (mapping.target.channel != source.id) continue;
            if (mapping.target.kind == AutomationTargetKind::device)
            {
                if (source.instrument && target.instrument && source.instrument->id == mapping.target.slot)
                    mapping.target.slot = target.instrument->id;
                else if (const auto found = std::find_if(source.plugins.begin(), source.plugins.end(), [&](const PluginSlot& slot) {
                    return slot.id == mapping.target.slot;
                }); found != source.plugins.end())
                {
                    const auto index = static_cast<size_t>(found - source.plugins.begin());
                    if (index < target.plugins.size()) mapping.target.slot = target.plugins[index].id;
                }
            }
            mapping.target.channel = target.id;
        }
}
}
