#include "InternalRecording.h"
#include "Session.h"
#include <bitset>

namespace studio
{
int internalInputTrack(std::span<const Track> tracks, const juce::Uuid& id)
{
    if (id.isNull()) return -1;
    const auto source = std::find_if(tracks.begin(), tracks.end(), [&](const Track& track) { return track.id == id; });
    return source == tracks.end() ? -1 : static_cast<int>(source - tracks.begin());
}

const char* internalInputProblem(std::span<const Track> tracks, const Track& destination)
{
    if (!destination.hasInternalInput()) return nullptr;
    const auto source = internalInputTrack(tracks, destination.internalInputSource);
    const auto target = internalInputTrack(tracks, destination.id);
    if (source < 0) return "Internal source unavailable";
    if (target < 0 || !destination.acceptsAudio()) return "Choose an audio recording track";
    if (source == target) return "A track cannot record its own output";

    std::bitset<64> visited, pending;
    pending.set(static_cast<size_t>(target));
    while (pending.any())
    {
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            if (!pending.test(i)) continue;
            if (i == static_cast<size_t>(source)) return "The recording track would feed its internal source";
            pending.reset(i);
            visited.set(i);
            const auto& from = i == static_cast<size_t>(target) ? destination : tracks[i];
            for (size_t j = 0; j < tracks.size(); ++j)
            {
                if (visited.test(j)) continue;
                const auto& to = j == static_cast<size_t>(target) ? destination : tracks[j];
                const auto downstream = from.outputGroup == to.id ||
                    std::any_of(from.sends.begin(), from.sends.end(), [&](const BusSend& send) { return send.bus == to.id; });
                const auto keys = to.dynamicsKey == from.id || std::any_of(to.plugins.begin(), to.plugins.end(),
                    [&](const PluginSlot& plugin) { return plugin.sidechainSource == from.id; });
                if (downstream || keys || to.internalInputSource == from.id) pending.set(j);
            }
        }
    }
    return nullptr;
}
}
