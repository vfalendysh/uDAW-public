#include "SidechainRender.h"
#include "HostModulation.h"
#include "SidechainRouting.h"
#include "PluginHost.h"

namespace studio
{
void prepareFreezeControls(Arrangement& render, const Arrangement& project)
{
    const auto& target = render.tracks.front().id;
    const auto gain = mixerTarget(target, AutomationParameter::gain);
    const auto balance = mixerTarget(target, AutomationParameter::balance);
    const auto staysLive = [&](const auto& assignment) {
        const auto& id = assignment.target;
        // Devices resolve by slot even if the insert moved since mapping.
        return id.kind == AutomationTargetKind::mixer &&
            (id.channel.isNull() || id.channel == project.master.id || id == gain || id == balance);
    };
    for (auto& bank : render.renderMacroBanks)
        for (auto& macro : bank.controls)
            std::erase_if(macro.assignments, staysLive);
    if (project.hostModulation)
    {
        auto graph = std::make_shared<HostModulationGraph>(*project.hostModulation);
        for (auto& source : graph->sources)
            std::erase_if(source.assignments, staysLive);
        render.hostModulation = std::move(graph);
    }
}

void includeSidechainRenderSources(Arrangement& render, const Arrangement& project)
{
    const auto& tracks = project.tracks;
    render.renderMacroBanks = project.renderMacroBanks;
    if (render.renderMacroBanks.empty())
        for (const auto& owner : tracks)
            if (owner.hostMacros) render.renderMacroBanks.push_back(*owner.hostMacros);
    std::array<int, 64> indices;
    indices.fill(-1);
    for (size_t i = 0; i < tracks.size(); ++i)
        for (size_t row = 0; row < render.tracks.size(); ++row)
            if (tracks[i].id == render.tracks[row].id)
                indices[i] = static_cast<int>(row);

    std::bitset<64> needed, processed, scanned, fed;
    const auto addKey = [&](const juce::Uuid& id, SidechainTap tap) {
        if (const auto source = sidechainTrack(tracks, id); source >= 0)
        {
            needed.set(static_cast<size_t>(source));
            if (tap != SidechainTap::preEffects)
                processed.set(static_cast<size_t>(source));
        }
    };
    const auto inspect = [&](const Track& track) {
        if (track.frozen || !track.mix.effectsEnabled) return;
        if (track.mix.dynamics[DynamicsProcessor::gate].enabled || track.mix.dynamics[DynamicsProcessor::compressor].enabled)
            addKey(track.dynamicsKey, track.dynamicsKeyTap);
        for (const auto& slot : track.plugins)
            if (!slot.bypassed && slot.live && slot.live->sidechainChannels() > 0)
                addKey(slot.sidechainSource, slot.sidechainTap);
    };
    for (const auto& track : render.tracks) inspect(track);
    inspect(render.master);
    auto pending = true;
    while (pending)
    {
        pending = false;
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            if (processed.test(i) && !scanned.test(i))
            {
                scanned.set(i);
                pending = true;
                const auto index = indices[i];
                inspect(index < 0 ? tracks[i] : render.tracks[static_cast<size_t>(index)]);
            }
            if (!needed.test(i) || !tracks[i].isGroup || fed.test(i)) continue;
            fed.set(i);
            pending = true;
            for (size_t member = 0; member < tracks.size(); ++member)
            {
                const auto& track = tracks[member];
                if (track.isGroup || track.mix.muted ||
                    (track.outputGroup != tracks[i].id && (!track.mix.effectsEnabled || track.sendGainTo(tracks[i].id) <= 0)))
                    continue;
                needed.set(member);
                processed.set(member);
            }
        }
    }

    std::array<int, 64> added;
    added.fill(-1);
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        if (indices[i] >= 0 || !needed.test(i)) continue;
        added[i] = indices[i] = static_cast<int>(render.tracks.size());
        render.sidechainOnly.set(render.tracks.size());
        auto key = tracks[i];
        key.mix.solo = false;
        if (!processed.test(i))
        {
            key.mix.effectsEnabled = false;
            key.plugins.clear();
        }
        render.tracks.push_back(std::move(key));
    }
    // A selected channel rendered directly can also feed a bus needed only as a key.
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        if (indices[i] < 0 || added[i] >= 0) continue;
        auto& channel = render.tracks[static_cast<size_t>(indices[i])];
        const auto bus = sidechainTrack(tracks, tracks[i].outputGroup);
        if (channel.outputGroup.isNull() && bus >= 0 && needed.test(static_cast<size_t>(bus)) &&
            indices[static_cast<size_t>(bus)] >= 0 && render.sidechainOnly.test(static_cast<size_t>(indices[static_cast<size_t>(bus)])))
            channel.outputGroup = tracks[i].outputGroup;
        if (!tracks[i].mix.effectsEnabled) continue;
        for (size_t send = 0; send < channel.sends.size(); ++send)
        {
            const auto target = sidechainTrack(tracks, tracks[i].sends[send].bus);
            if (target >= 0 && needed.test(static_cast<size_t>(target)) && channel.sends[send].bus.isNull())
                channel.sends[send] = tracks[i].sends[send];
        }
    }
    for (auto clip : project.clips)
        if (const auto index = added[static_cast<size_t>(clip.track)]; index >= 0)
        {
            clip.track = index;
            render.clips.push_back(std::move(clip));
        }
    for (size_t i = 0; i < tracks.size(); ++i)
        if (added[i] >= 0 && tracks[i].isMidi)
            for (const auto& clip : project.midiClips)
                if (clip.track == tracks[i].id) render.midiClips.push_back(clip);
}
}
