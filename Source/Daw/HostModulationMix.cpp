#include "HostModulationMix.h"
#include "Session.h"

namespace studio
{
namespace
{
int channelIndex(const Arrangement& state, const juce::Uuid& id)
{
    if (id.isNull() || id == state.master.id) return -1;
    const auto track = std::find_if(state.tracks.begin(), state.tracks.end(), [&](const Track& row) { return row.id == id; });
    return track == state.tracks.end() ? -2 : static_cast<int>(track - state.tracks.begin());
}

constexpr int mixerPosition(int channel, AutomationParameter parameter)
{
    return (channel + 1) * 32 + static_cast<int>(parameter);
}

constexpr int devicePosition(int channel, int insert) { return (channel + 1) * 32 + insert + 9; }

int64_t phaseFrames(int64_t frame) noexcept
{
    const auto rest = frame % HostModulationMix::controlFrames;
    return rest >= 0 ? rest : rest + HostModulationMix::controlFrames;
}
}

void HostModulationMix::prepare(const Arrangement& state, double sampleRate)
{
    const auto* previousGraph = std::exchange(graph, state.hostModulation.get());
    bindingCount = 0;
    followerChannels.reset();
    if (!graph)
    {
        if (previousGraph) reset();
        return;
    }
    timing = state.timing();
    rate = sampleRate;
    const auto previous = followers;
    followers.fill({});
    for (size_t index = 0; index < graph->sources.size(); ++index)
    {
        const auto& source = graph->sources[index];
        if (source.bypass) continue;
        const auto isFollower = source.kind == HostModulationKind::follower;
        const auto owner = isFollower ? channelIndex(state, source.followerChannel) : -2;
        if (isFollower && owner == -2) continue;
        const auto begin = bindingCount;
        for (const auto& assignment : source.assignments)
        {
            if (bindingCount == bindings.size()) break;
            if (assignment.depth == 0) continue;
            const auto& target = assignment.target;
            if (target.kind == AutomationTargetKind::device)
            {
                const auto place = locatePluginAutomation(state, {target.channel, -1, {}, target.slot});
                if (!place.found() || (isFollower && (place.track != owner || place.insert < 0))) continue;
                const auto* track = automationTrack(state, place.track);
                const auto* slot = pluginAutomationSlot(*track, place.insert);
                if (!slot || !slot->live || slot->bypassed || track->frozen || (place.insert >= 0 && !track->mix.effectsEnabled)) continue;
                bindings[bindingCount++] = {devicePosition(place.track, place.insert), index, &target.parameter, assignment.depth};
            }
            else
            {
                const auto channel = channelIndex(state, target.channel);
                if (channel == -2 || (isFollower && channel != owner)) continue;
                const auto field = std::find_if(hostMixerTargets.begin(), hostMixerTargets.end(), [&](AutomationParameter parameter) {
                    return target.parameter == automationFields[static_cast<size_t>(parameter)].property;
                });
                if (field == hostMixerTargets.end() || !hostModulationNativeTarget(*automationTrack(state, channel), *field)) continue;
                bindings[bindingCount++] = {mixerPosition(channel, *field), index, nullptr, assignment.depth};
            }
        }
        if (isFollower && begin != bindingCount)
        {
            const auto same = std::find_if(previous.begin(), previous.end(), [&](const Follower& row) {
                return row.id == source.id && row.attackMs == source.attackMs && row.releaseMs == source.releaseMs;
            });
            auto& follower = followers[index];
            if (same != previous.end() && followerRate == rate) follower = *same;
            else follower = {source.id, owner, source.attackMs, source.releaseMs,
                hostFollowerCoefficient(source.attackMs, rate), hostFollowerCoefficient(source.releaseMs, rate)};
            follower.channel = owner;
            followerChannels.set(static_cast<size_t>(owner + 1));
        }
    }
    followerRate = rate;
    std::sort(bindings.begin(), bindings.begin() + bindingCount, [](const auto& a, const auto& b) {
        if (a.address != b.address) return a.address < b.address;
        return a.parameter && b.parameter && *a.parameter < *b.parameter;
    });
}

void HostModulationMix::reset() noexcept
{
    anchored = false;
    for (auto& follower : followers) follower.level = follower.held = 0;
}

void HostModulationMix::beginBlock(int64_t rawFrame, bool timeline) noexcept
{
    if (bindingCount == 0) return;
    frameBias = timeline ? phaseFrames(rawFrame) : 0;
    const auto quantum = rawFrame - frameBias;
    if (!anchored || lastQuantum != quantum || !timeline)
        for (auto& follower : followers) follower.held = follower.level;
    lastQuantum = quantum;
    anchored = timeline;
}

int HostModulationMix::limitBlock(int64_t rawFrame, int frames) const noexcept
{
    return bindingCount == 0 ? frames : std::min(frames, static_cast<int>(controlFrames - phaseFrames(rawFrame)));
}

bool HostModulationMix::follows(int channel) const noexcept
{
    return followerChannels.test(static_cast<size_t>(channel + 1));
}

void HostModulationMix::observe(int channel, const float* left, const float* right, int count) noexcept
{
    if (!follows(channel)) return;
    for (auto& follower : followers)
        if (follower.channel == channel)
            for (int i = 0; i < count; ++i)
                follower.level = followHostPeak(follower.level, std::max(std::abs(left[i]), std::abs(right[i])),
                                              follower.attack, follower.release);
}

std::span<const HostModulationMix::Binding> HostModulationMix::at(int address) const
{
    const auto end = bindings.begin() + bindingCount;
    const auto first = std::lower_bound(bindings.begin(), end, address, [](const auto& row, int value) { return row.address < value; });
    const auto last = std::upper_bound(first, end, address, [](int value, const auto& row) { return value < row.address; });
    return {first, last};
}

float HostModulationMix::amount(const Binding& binding, int64_t frame) const
{
    const auto& source = graph->sources[binding.source];
    const auto value = source.kind == HostModulationKind::follower ? followers[binding.source].held :
        syncedHostModulation(source, timing, (frame - frameBias) / rate);
    return value * binding.depth;
}

float HostModulationMix::mixerOffset(int channel, AutomationParameter parameter, int64_t frame) const
{
    if (channel < -1 || bindingCount == 0) return 0;
    float sum = 0;
    for (const auto& binding : at(mixerPosition(channel, parameter))) sum += amount(binding, frame);
    return sum;
}

std::span<const HostMacroParameterOffset> HostModulationMix::device(int channel, int insert, int64_t frame,
                                                                std::span<const HostMacroParameterOffset> macros)
{
    if (bindingCount == 0) return macros;
    const auto entries = at(devicePosition(channel, insert));
    if (entries.empty()) return macros;
    auto base = macros.begin();
    auto added = entries.begin();
    size_t count = 0;
    while (base != macros.end() || added != entries.end())
    {
        if (base != macros.end() && (added == entries.end() || *base->parameter < *added->parameter))
        {
            combined[count++] = *base++;
            continue;
        }
        const auto* parameter = added->parameter;
        float sum = 0;
        if (base != macros.end() && *base->parameter == *parameter) sum = (base++)->amount;
        do { sum += amount(*added++, frame); }
        while (added != entries.end() && *added->parameter == *parameter);
        if (sum != 0) combined[count++] = {parameter, sum, 0};
    }
    return {combined.data(), count};
}
}
