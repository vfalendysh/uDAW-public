#include "../HostMacros.h"

namespace studio
{
namespace
{
bool number(const juce::var& value) { return value.isInt() || value.isDouble(); }

std::optional<juce::Uuid> identity(const juce::var& value)
{
    if (!value.isString()) return {};
    const juce::Uuid id(value.toString());
    return id.toString() == value.toString() ? std::optional{id} : std::nullopt;
}
}

juce::var encodeHostMacros(const HostMacroBank& bank)
{
    juce::Array<juce::var> rows;
    for (const auto& macro : bank.controls)
    {
        juce::Array<juce::var> midi;
        if (macro.midi) midi = {macro.midi->channel, macro.midi->number, macro.midi->pitch};
        juce::Array<juce::var> maps;
        for (const auto& map : macro.assignments)
            maps.add(juce::Array<juce::var>{static_cast<int>(map.target.kind), map.target.channel.toString(),
                map.target.slot.toString(), map.target.parameter, map.name, map.low, map.high, map.anchor,
                map.reverse, static_cast<int>(map.curve)});
        rows.add(juce::Array<juce::var>{macro.name, macro.value, macro.bypass, std::move(midi), std::move(maps)});
    }
    return juce::var(std::move(rows));
}

std::optional<HostMacroBank> decodeHostMacros(const juce::var& data)
{
    const auto* rows = data.getArray();
    if (!rows || rows->size() != static_cast<int>(HostMacroBank::count)) return {};
    HostMacroBank bank;
    for (int i = 0; i < rows->size(); ++i)
    {
        const auto* row = rows->getReference(i).getArray();
        if (!row || row->size() != 5 || !(*row)[0].isString() || !number((*row)[1]) || !(*row)[2].isBool()) return {};
        auto& macro = bank.controls[static_cast<size_t>(i)];
        macro.name = (*row)[0].toString();
        macro.value = static_cast<float>((*row)[1]);
        macro.bypass = static_cast<bool>((*row)[2]);
        const auto* midi = row->getReference(3).getArray();
        const auto* maps = row->getReference(4).getArray();
        if (!midi || !maps || maps->size() > static_cast<int>(HostMacro::maxAssignments)) return {};
        if (!midi->isEmpty())
        {
            if (midi->size() != 3 || !(*midi)[0].isInt() || !(*midi)[1].isInt() || !(*midi)[2].isBool()) return {};
            macro.midi = SurfaceKey{static_cast<int>((*midi)[0]), static_cast<int>((*midi)[1]), false,
                                    static_cast<bool>((*midi)[2])};
        }
        for (const auto& item : *maps)
        {
            const auto* map = item.getArray();
            if (!map || map->size() != 10 || !(*map)[0].isInt() || !(*map)[3].isString() || !(*map)[4].isString() ||
                !number((*map)[5]) || !number((*map)[6]) || !number((*map)[7]) || !(*map)[8].isBool() || !(*map)[9].isInt()) return {};
            const auto track = identity((*map)[1]);
            const auto slot = identity((*map)[2]);
            if (!track || !slot) return {};
            macro.assignments.push_back({{static_cast<AutomationTargetKind>(static_cast<int>((*map)[0])),
                *track, *slot, (*map)[3].toString()}, (*map)[4].toString(), static_cast<float>((*map)[5]),
                static_cast<float>((*map)[6]), static_cast<float>((*map)[7]), static_cast<bool>((*map)[8]),
                static_cast<HostMacroCurve>(static_cast<int>((*map)[9]))});
        }
    }
    return bank.valid() ? std::optional{std::move(bank)} : std::nullopt;
}
}
