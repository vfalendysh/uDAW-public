#include "SelectedRender.h"
#include "Bounce.h"
#include "GroupRouting.h"
#include "HostModulation.h"
#include "Mixer.h"
#include <limits>

namespace
{
juce::String prepareChannel(Track& channel, double rate, bool required)
{
    if (channel.frozen)
    {
        channel.plugins.clear();
        channel.instrument.reset();
        return {};
    }
    const auto clone = [&](PluginSlot& slot, bool instrument) -> juce::String {
        if (!slot.live || !slot.live->canProcess())
        {
            if (!required) { slot.live.reset(); return {}; }
            return "Load or bypass " + slot.name + " before rendering " + channel.name + ".";
        }
        juce::String problem;
        slot.live = PluginRuntime::cloneForOffline(slot, rate, problem, instrument);
        return slot.live ? juce::String{} : "Could not prepare " + slot.name + ": " + problem;
    };
    if (channel.instrument && !channel.instrument->bypassed)
        if (const auto error = clone(*channel.instrument, true); error.isNotEmpty()) return error;
    if (channel.mix.effectsEnabled)
        for (auto& slot : channel.plugins)
            if (!slot.bypassed)
                if (const auto error = clone(slot, false); error.isNotEmpty()) return error;
    return {};
}
}

juce::String Session::prepareSelectedRender(TimeRange range, const std::vector<juce::Uuid>& ids,
                                           const studio::SelectedRenderOptions& options, InstrumentBounce& request) const
{
    if (!range.valid() || !std::isfinite(range.start) || !std::isfinite(range.end) ||
        range.start < 0 || range.end > maxTime || ids.empty())
        return "Select tracks and a time range to render.";

    int64_t budget;
    auto selection = std::make_shared<studio::SelectedRender>();
    {
        const std::scoped_lock guard(mutex);
        if (!takes.empty() || (!options.master && state.tracks.size() >= 64))
            return "Stop recording and make room for a new audio track.";
        if (studio::requiresHardwarePrint(state)) return studio::hardwareOfflineMessage;
        request.renderProject = state;
        request.revision = state.revision;
        request.rate = rate;
        budget = availableMemory();
        const auto trackVersion = [&](const Track& track) {
            if (track.instrument && track.instrument->live)
                request.pluginVersions.emplace_back(track.instrument->live, track.instrument->live->changes());
            for (const auto& slot : track.plugins)
                if (slot.live) request.pluginVersions.emplace_back(slot.live, slot.live->changes());
        };
        for (const auto& track : state.tracks) trackVersion(track);
        if (options.master) trackVersion(state.master);
    }

    auto& render = request.renderProject;
    selection->groups = options.groups;
    selection->sends = options.sends;
    selection->end = range.end;
    render.selectedRender = selection;
    render.outputControl = {};
    const auto mix = render.master.mix;
    if (!options.master)
    {
        auto macros = render.master.hostMacros;
        render.master = Track{"Master"};
        render.master.hostMacros = std::move(macros);
    }
    render.master.mix.sharedReverbReturn = options.returns ? mix.sharedReverbReturn : 0;
    render.master.mix.sharedDelayReturn = options.returns ? mix.sharedDelayReturn : 0;
    // The mixer gates shared returns on this flag even on a neutral Master.
    if (!options.master) render.master.mix.effectsEnabled = options.returns;

    for (size_t i = 0; i < render.tracks.size(); ++i)
    {
        auto& channel = render.tracks[i];
        selection->muted.set(i, channel.mix.muted);
        channel.mix.solo = false;
        const auto selected = !channel.isGroup && std::find(ids.begin(), ids.end(), channel.id) != ids.end();
        selection->sources.set(i, selected);
        render.sidechainOnly.set(i, !selected && !channel.isGroup);
        if (selected)
        {
            if (options.muteSources && !options.master && channel.editLock != EditLock::none)
                return "Unlock the source tracks before muting them.";
            channel.mix.muted = false;
            request.mergedTracks.push_back(channel.id);
        }
    }
    if (selection->sources.none() || request.mergedTracks.size() != ids.size())
        return "Select audio or instrument tracks to render.";

    auto preroll = 3.0;
    const GroupRouting routing(render);
    for (size_t i = 0; i < render.tracks.size(); ++i)
    {
        auto& channel = render.tracks[i];
        render.sidechainOnly.set(i, !routing.audible[i] && !routing.hasSends[i]);
        if (channel.isGroup && (routing.suppliesKey[i] || routing.processedKey[i]))
        {
            auto keyBus = std::make_shared<Track>(channel);
            if (routing.processedKey[i])
            {
                if (const auto error = prepareChannel(*keyBus, request.rate, routing.audible[i]); error.isNotEmpty())
                    return error;
            }
            selection->keyBuses[i] = std::move(keyBus);
        }
        if (!routing.processes(i))
        {
            // The mixer advances even inaudible devices. Never give it the live session's instances.
            for (auto& slot : channel.plugins) slot.live.reset();
            if (channel.instrument)
            {
                const bool follows = render.hostModulation && std::any_of(render.hostModulation->sources.begin(),
                    render.hostModulation->sources.end(), [&](const auto& source) {
                        return !source.bypass && source.kind == studio::HostModulationKind::follower &&
                               source.followerChannel == channel.id;
                    });
                if (!follows || channel.instrument->bypassed) channel.instrument->live.reset();
                else if (const auto error = prepareChannel(channel, request.rate, false); error.isNotEmpty()) return error;
            }
            continue;
        }
        preroll = std::max(preroll, studio::channelPrerollSeconds(channel));
        if (!channel.isGroup || routing.audible[i])
            if (const auto error = prepareChannel(channel, request.rate, selection->sources.test(i) || routing.audible[i]); error.isNotEmpty())
                return error;
    }
    if (options.master)
    {
        preroll = std::max(preroll, studio::channelPrerollSeconds(render.master));
        if (const auto error = prepareChannel(render.master, request.rate, true); error.isNotEmpty()) return error;
    }
    if (options.returns)
        preroll = std::max(preroll, 8 * 60.0 / render.timing().minimumBpm(0, range.end));

    const auto warmStart = std::max(0.0, range.start - preroll);
    const auto hasAudio = std::any_of(render.clips.begin(), render.clips.end(), [&](const Clip& clip) {
        const auto track = static_cast<size_t>(clip.track);
        const auto lane = render.tracks[track].frozen ? Clip::frozenLane : 0;
        return selection->sources.test(track) && !clip.muted && clip.lane == lane &&
            clip.start < range.end && clip.end() > warmStart;
    });
    const auto timing = render.timing();
    const auto cutoffBeat = timing.midiQuarterAtTime(range.end);
    const auto startBeat = timing.midiQuarterAtTime(warmStart);
    const auto hasMidi = std::any_of(render.midiClips.begin(), render.midiClips.end(), [&](const MidiClip& clip) {
        return !clip.muted && clip.takeLane == 0 && !clip.pattern->notes.empty() && clip.beat < cutoffBeat &&
            clip.end() > startBeat && std::find(request.mergedTracks.begin(), request.mergedTracks.end(), clip.track) != request.mergedTracks.end();
    });
    if (!hasAudio && !hasMidi) return "The selected range has no audio or MIDI to render.";

    for (auto& clip : render.midiClips)
        if (clip.beat < cutoffBeat && clip.end() > cutoffBeat)
            clip.length = cutoffBeat - clip.beat;
    std::erase_if(render.midiClips, [cutoffBeat](const MidiClip& clip) { return clip.beat >= cutoffBeat; });

    const auto first = std::llround(range.start * request.rate);
    const auto last = std::llround(range.end * request.rate);
    const auto end = options.tails ? std::min<int64_t>(std::llround(maxTime * request.rate),
                    std::max<int64_t>(last, Mixer::endFrame(render, request.rate))) : last;
    const auto length = end - first;
    if (length <= 0 || length > std::numeric_limits<int>::max() ||
        length > std::min<int64_t>(budget, (1LL << 30) - 4096) / static_cast<int64_t>(2 * sizeof(float)))
        return "The rendered audio would exceed the project memory budget.";

    request.firstFrame = first;
    request.frameCount = static_cast<int>(length);
    request.channels = 2;
    request.preroll = std::min<int64_t>(first, std::llround(preroll * request.rate));
    request.exportOnly = options.master;
    request.muteSource = options.muteSources && !options.master;
    request.rangeName = request.mergedTracks.size() == 1
        ? std::find_if(render.tracks.begin(), render.tracks.end(), [&](const Track& t) { return t.id == request.mergedTracks.front(); })->name
            .substring(0, 98) + " (Rendered)"
        : juce::String{"Selected paths (Rendered)"};
    return {};
}
