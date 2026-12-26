#include "HostMacroMix.h"
#include "Session.h"

namespace studio
{
namespace
{
constexpr int position(int channel, int insert) { return (channel + 1) * 32 + (insert + 1); }
}

void HostMacroMix::prepare(const Arrangement& project)
{
    mixerOffsets = {};
    deviceCount = 0;
    const auto addBank = [&](const HostMacroBank& bank) {
        for (const auto& macro : bank.controls)
        {
            if (macro.bypass) continue;
            for (const auto& mapping : macro.assignments)
            {
                const auto amount = mapping.offset(macro.value);
                if (amount == 0) continue;
                const auto& id = mapping.target;
                if (id.kind == AutomationTargetKind::device)
                {
                    const auto place = locatePluginAutomation(project, {id.channel, -1, {}, id.slot});
                    if (place.found() && deviceCount < deviceOffsets.size())
                        deviceOffsets[deviceCount++] = {&id.parameter, amount, position(place.track, place.insert)};
                    continue;
                }
                const auto field = std::find_if(hostMixerTargets.begin(), hostMixerTargets.end(), [&](AutomationParameter candidate) {
                    return id.parameter == automationFields[static_cast<size_t>(candidate)].property;
                });
                if (field == hostMixerTargets.end()) continue;
                size_t channel = 0;
                if (!id.channel.isNull() && id.channel != project.master.id)
                {
                    const auto owner = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& target) {
                        return target.id == id.channel;
                    });
                    if (owner == project.tracks.end()) continue;
                    channel = static_cast<size_t>(owner - project.tracks.begin() + 1);
                }
                if (channel < mixerOffsets.size())
                    mixerOffsets[channel][static_cast<size_t>(field - hostMixerTargets.begin())] += amount;
            }
        }
    };
    if (project.renderMacroBanks.empty())
    {
        for (const auto& source : project.tracks)
            if (source.hostMacros) addBank(*source.hostMacros);
    }
    else
        for (const auto& bank : project.renderMacroBanks) addBank(bank);
    auto end = deviceOffsets.begin() + deviceCount;
    std::sort(deviceOffsets.begin(), end, [](const auto& a, const auto& b) {
        return a.position == b.position ? *a.parameter < *b.parameter : a.position < b.position;
    });
    size_t count = 0;
    for (auto item = deviceOffsets.begin(); item != end; ++item)
        if (count > 0 && item->position == deviceOffsets[count - 1].position && *item->parameter == *deviceOffsets[count - 1].parameter)
            deviceOffsets[count - 1].amount += item->amount;
        else
            deviceOffsets[count++] = *item;
    deviceCount = count;
}

float HostMacroMix::mixerOffset(int channel, AutomationParameter field) const noexcept
{
    if (channel < -1 || channel >= static_cast<int>(channels - 1)) return 0;
    const auto parameter = std::find(hostMixerTargets.begin(), hostMixerTargets.end(), field);
    jassert(parameter != hostMixerTargets.end());
    return mixerOffsets[static_cast<size_t>(channel + 1)][static_cast<size_t>(parameter - hostMixerTargets.begin())];
}

std::span<const HostMacroParameterOffset> HostMacroMix::device(int channel, int insert) const noexcept
{
    const auto address = position(channel, insert);
    const auto begin = deviceOffsets.begin();
    const auto end = begin + deviceCount;
    const auto first = std::lower_bound(begin, end, address, [](const auto& item, int id) { return item.position < id; });
    const auto last = std::upper_bound(first, end, address, [](int id, const auto& item) { return id < item.position; });
    return {first, last};
}
}
