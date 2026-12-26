#include "GroupRouting.h"
#include "SelectedRender.h"

GroupRouting::GroupRouting(const Arrangement& project, int outputChannels, const std::bitset<64>* advanced)
{
    using namespace studio;
    const auto& tracks = project.tracks;
    const auto* selected = project.selectedRender.get();
    destination.fill(-1);
    keyDestination.fill(-1);
    for (auto& row : sendTargets) row.fill(-1);
    keySendTargets = sendTargets;
    auto configuredDestinations = destination;
    auto configuredSends = sendTargets;
    SidechainGraph graph(tracks);
    const auto findBus = [&](const juce::Uuid& id) {
        const auto index = sidechainTrack(tracks, id);
        return index >= 0 && tracks[static_cast<size_t>(index)].isGroup ? index : -1;
    };
    const bool solo = std::any_of(tracks.begin(), tracks.end(), [](const Track& track) { return track.mix.solo; });
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const auto& track = tracks[i];
        if (advanced) cue[i] = advanced->test(i);
        if (track.isGroup) continue;
        if (!advanced)
            for (size_t pair = 0; pair < CueSend::pairCount; ++pair)
                cue[i] |= outputChannels >= 4 + 2 * static_cast<int>(pair) &&
                    track.cueSends[pair].level > 0 && project.cueMasters[pair] > 0;
        const auto allowed = [&](int target) {
            const auto* bus = target < 0 ? nullptr : &tracks[static_cast<size_t>(target)];
            return !project.sidechainOnly.test(i) && (target < 0 || !project.sidechainOnly.test(static_cast<size_t>(target))) &&
                !track.mix.muted && (!bus || !bus->mix.muted) && (!solo || track.mix.solo || (bus && bus->mix.solo));
        };
        configuredDestinations[i] = findBus(track.outputGroup);
        const auto dry = destination[i] = !selected || selected->groups ? configuredDestinations[i] : -1;
        dryFeed[i] = allowed(dry);
        directDry[i] = !selected && dry >= 0 && project.sidechainOnly.test(static_cast<size_t>(dry)) && allowed(-1);
        audible[i] = dryFeed[i] || directDry[i];
        if (dry >= 0 && dryFeed[i]) audible[static_cast<size_t>(dry)] = true;
        if (!track.mix.effectsEnabled) continue;
        for (size_t slot = 0; slot < track.sends.size(); ++slot)
            if (track.sends[slot].gain > 0)
                if (const auto target = findBus(track.sends[slot].bus); target >= 0)
                {
                    configuredSends[i][slot] = target;
                    if ((!selected || selected->sends) && allowed(target))
                    {
                        sendTargets[i][slot] = target;
                        hasSends[i] = true;
                        audible[static_cast<size_t>(target)] = true;
                    }
                }
    }

    std::bitset<64> activated, expandedBuses;
    const auto activateKey = [&](const juce::Uuid& source, SidechainTap tap, int target) -> SidechainRoute {
        const SidechainRoute route{sidechainTrack(tracks, source), tap};
        if (route.track < 0 || !graph.addKey(tracks, route, target)) return {};
        const auto index = static_cast<size_t>(route.track);
        if (tap == SidechainTap::preEffects)
        {
            suppliesKey[index] = true;
            keyProcessing[index] |= tracks[index].isGroup;
        }
        else
            processedKey[index] = keyProcessing[index] = true;
        return route;
    };
    const auto activate = [&](const Track& track, size_t index) {
        if (track.frozen || !track.mix.effectsEnabled) return;
        for (size_t slot = 0; slot < track.plugins.size(); ++slot)
            if (const auto& plugin = track.plugins[slot]; !plugin.bypassed && plugin.live && !plugin.sidechainSource.isNull())
            {
                const auto route = plugin.live->sidechainChannels() > 0
                    ? activateKey(plugin.sidechainSource, plugin.sidechainTap, static_cast<int>(index))
                    : SidechainRoute{};
                if (route.track < 0)
                    unavailableKeys[index] |= static_cast<uint16_t>(1u << slot);
                pluginKeys[index][slot] = route;
            }
        if (index < tracks.size() && (track.mix.dynamics[DynamicsProcessor::gate].enabled ||
                                      track.mix.dynamics[DynamicsProcessor::compressor].enabled))
            keySource[index] = activateKey(track.dynamicsKey, track.dynamicsKeyTap, static_cast<int>(index));
    };
    activate(project.master, masterKeys);
    bool progress = true;
    while (progress)
    {
        progress = false;
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            if (processes(i) && !activated.test(i))
            {
                activated.set(i);
                activate(tracks[i], i);
                progress = true;
            }
            if (tracks[i].isGroup && (suppliesKey[i] || processedKey[i]) && !expandedBuses.test(i))
            {
                expandedBuses.set(i);
                progress = true;
                for (size_t member = 0; member < tracks.size(); ++member)
                {
                    if (selected ? selected->muted.test(member) : tracks[member].mix.muted) continue;
                    if (configuredDestinations[member] == static_cast<int>(i))
                    {
                        keyProcessing[member] = true;
                        if (selected) keyDestination[member] = static_cast<int>(i);
                        else dryFeed[member] = true;
                    }
                    for (size_t slot = 0; slot < BusSend::maxSlots; ++slot)
                        if (configuredSends[member][slot] == static_cast<int>(i))
                        {
                            if (selected)
                            {
                                keySendTargets[member][slot] = static_cast<int>(i);
                                keyProcessing[member] = true;
                            }
                            else
                            {
                                sendTargets[member][slot] = static_cast<int>(i);
                                hasSends[member] = true;
                            }
                        }
                }
            }
        }
    }
    order = graph.order(tracks);
}
