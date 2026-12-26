#include "SidechainRouting.h"
#include "Session.h"

namespace studio
{
namespace
{
const Track& current(const Track& track, const Track* replacement)
{
    return replacement && replacement->id == track.id ? *replacement : track;
}
}

int sidechainTrack(std::span<const Track> tracks, const juce::Uuid& id)
{
    if (id.isNull()) return -1;
    const auto it = std::find_if(tracks.begin(), tracks.end(), [&](const Track& track) {
        return track.id == id && (track.acceptsAudio() || track.isGroup);
    });
    return it == tracks.end() ? -1 : static_cast<int>(it - tracks.begin());
}

SidechainGraph::SidechainGraph(std::span<const Track> tracks, const Track* replacement)
{
    const auto busIndex = [&](const juce::Uuid& id) {
        const auto index = sidechainTrack(tracks, id);
        return index >= 0 && tracks[static_cast<size_t>(index)].isGroup ? index : -1;
    };
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const auto& track = current(tracks[i], replacement);
        if (track.isGroup) continue;
        if (const auto index = busIndex(track.outputGroup); index >= 0)
            children[i].set(static_cast<size_t>(index));
        for (const auto& send : track.sends)
            if (const auto index = busIndex(send.bus); index >= 0)
                children[i].set(static_cast<size_t>(index));
    }
}

bool SidechainGraph::add(int source, int target)
{
    if (source < 0 || target < 0 || target >= static_cast<int>(children.size())) return true;
    if (source == target) return false;
    auto& edges = children[static_cast<size_t>(source)];
    if (edges.test(static_cast<size_t>(target))) return true;
    std::bitset<64> visited, work;
    work.set(static_cast<size_t>(target));
    while (work.any())
    {
        if (work.test(static_cast<size_t>(source))) return false;
        for (size_t i = 0; i < children.size(); ++i)
            if (work.test(i))
            {
                if (i == static_cast<size_t>(source)) return false;
                visited.set(i);
                work.reset(i);
                work |= children[i] & ~visited;
            }
    }
    edges.set(static_cast<size_t>(target));
    return true;
}

bool SidechainGraph::addKey(std::span<const Track> tracks, SidechainRoute key, int target)
{
    if (key.track < 0) return true;
    if (key.track == target) return false;
    // A track's pre-effects input is available before any channel processing.
    return (key.tap == SidechainTap::preEffects && !tracks[static_cast<size_t>(key.track)].isGroup) ||
        add(key.track, target);
}

std::array<size_t, 64> SidechainGraph::order(std::span<const Track> tracks) const
{
    std::array<size_t, 64> result{};
    std::array<int, 64> incoming{};
    for (size_t from = 0; from < tracks.size(); ++from)
        for (size_t to = 0; to < tracks.size(); ++to)
            if (children[from].test(to)) ++incoming[to];
    for (size_t row = 0; row < tracks.size(); ++row)
    {
        auto index = size_t{0};
        // Keep the existing track-before-group order where dependencies permit.
        while (index < tracks.size() && (incoming[index] != 0 || tracks[index].isGroup)) ++index;
        if (index == tracks.size())
        {
            index = 0;
            while (index < tracks.size() && incoming[index] != 0) ++index;
        }
        jassert(index < tracks.size());
        if (index == tracks.size()) break;
        result[row] = index;
        incoming[index] = -1;
        for (size_t to = 0; to < tracks.size(); ++to)
            if (children[index].test(to)) --incoming[to];
    }
    return result;
}

bool sidechainRoutingValid(std::span<const Track> tracks, const Track& master, const Track* replacement)
{
    SidechainGraph graph(tracks, replacement);
    const auto add = [&](const Track& track, int target) {
        if (!validSidechainTap(track.dynamicsKeyTap)) return false;
        if (!graph.addKey(tracks, {sidechainTrack(tracks, track.dynamicsKey), track.dynamicsKeyTap}, target)) return false;
        return std::all_of(track.plugins.begin(), track.plugins.end(), [&](const auto& slot) {
            return validSidechainTap(slot.sidechainTap) &&
                graph.addKey(tracks, {sidechainTrack(tracks, slot.sidechainSource), slot.sidechainTap}, target);
        });
    };
    for (size_t i = 0; i < tracks.size(); ++i)
        if (!add(current(tracks[i], replacement), static_cast<int>(i))) return false;
    return add(current(master, replacement), 64);
}
}
