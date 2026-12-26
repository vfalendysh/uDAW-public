#include "../HostModulation.h"

namespace studio
{
namespace
{
bool number(const juce::var& value) { return value.isInt() || value.isInt64() || value.isDouble(); }

std::optional<juce::Uuid> id(const juce::var& value)
{
    if (!value.isString()) return {};
    const juce::Uuid parsed(value.toString());
    return parsed.toString() == value.toString() ? std::optional{parsed} : std::nullopt;
}
}

juce::var encodeHostModulation(const HostModulationGraph& graph)
{
    juce::Array<juce::var> rows;
    for (const auto& source : graph.sources)
    {
        juce::Array<juce::var> nodes;
        for (const auto point : source.curve) nodes.add(static_cast<double>(point));
        juce::Array<juce::var> targets;
        for (const auto& target : source.assignments)
            targets.add(juce::Array<juce::var>{static_cast<int>(target.target.kind), target.target.channel.toString(),
                target.target.slot.toString(), target.target.parameter, target.label, static_cast<double>(target.depth)});
        rows.add(juce::Array<juce::var>{source.id.toString(), source.name, static_cast<int>(source.kind), static_cast<int>(source.reset),
                 static_cast<int>(source.period), source.bypass, source.followerChannel.toString(), static_cast<double>(source.attackMs),
                 static_cast<double>(source.releaseMs), std::move(nodes), std::move(targets)});
    }
    return juce::var(std::move(rows));
}

std::optional<HostModulationGraph> decodeHostModulation(const juce::var& input)
{
    const auto* rows = input.getArray();
    if (!rows || rows->size() > static_cast<int>(HostModulationGraph::maxSources)) return {};
    HostModulationGraph result;
    for (const auto& entry : *rows)
    {
        const auto* row = entry.getArray();
        if (!row || row->size() != 11 || !(*row)[1].isString() || !(*row)[2].isInt() || !(*row)[3].isInt() ||
            !(*row)[4].isInt() || !(*row)[5].isBool() || !number((*row)[7]) || !number((*row)[8])) return {};
        const auto sourceId = id((*row)[0]);
        const auto channel = id((*row)[6]);
        const auto* nodes = row->getReference(9).getArray();
        const auto* targets = row->getReference(10).getArray();
        if (!sourceId || !channel || !nodes || nodes->size() != static_cast<int>(hostModulationNodes) || !targets ||
            targets->size() > static_cast<int>(HostModulationSource::maxTargets)) return {};
        auto& source = result.sources.emplace_back();
        source.id = *sourceId;
        source.name = (*row)[1].toString();
        source.kind = static_cast<HostModulationKind>(static_cast<int>((*row)[2]));
        source.reset = static_cast<HostModulationReset>(static_cast<int>((*row)[3]));
        source.period = static_cast<size_t>(static_cast<int>((*row)[4]));
        source.bypass = static_cast<bool>((*row)[5]);
        source.followerChannel = *channel;
        source.attackMs = static_cast<float>((*row)[7]);
        source.releaseMs = static_cast<float>((*row)[8]);
        for (int i = 0; i < nodes->size(); ++i)
        {
            if (!number((*nodes)[i])) return {};
            source.curve[static_cast<size_t>(i)] = static_cast<float>((*nodes)[i]);
        }
        for (const auto& encoded : *targets)
        {
            const auto* target = encoded.getArray();
            if (!target || target->size() != 6 || !(*target)[0].isInt() || !(*target)[3].isString() ||
                !(*target)[4].isString() || !number((*target)[5])) return {};
            const auto owner = id((*target)[1]);
            const auto slot = id((*target)[2]);
            if (!owner || !slot) return {};
            source.assignments.push_back({{static_cast<AutomationTargetKind>(static_cast<int>((*target)[0])), *owner, *slot,
                (*target)[3].toString()}, (*target)[4].toString(), static_cast<float>((*target)[5])});
        }
    }
    return result.valid() ? std::optional{std::move(result)} : std::nullopt;
}
}
