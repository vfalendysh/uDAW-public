#include "GroupRouting.h"
#include "Mixer.h"
#include "SelectedRender.h"

void Mixer::prepareSelectedRender(const Arrangement& state)
{
    if (state.selectedRender && state.hostModulation)
        keyModulation = std::make_unique<studio::HostModulationMix>();
    if (state.selectedRender)
        for (size_t i = 0; i < state.tracks.size(); ++i)
            if (state.selectedRender->keyBuses[i]) selectedKeyBuses[i] = std::make_unique<Channel>(rate);
}

void Mixer::processSelectedKeyBus(const Arrangement& state, const GroupRouting& routing, const LatencyPlan& latency,
                                  size_t track, Block& left, Block& right, int count, int64_t start,
                                  bool timeline, bool transportPlaying)
{
    auto& shadow = *selectedKeyBuses[track];
    const auto& channel = *state.selectedRender->keyBuses[track];
    std::copy_n(shadow.groupLeft.begin(), count, left.begin());
    std::copy_n(shadow.groupRight.begin(), count, right.begin());
    if (routing.suppliesKey[track])
        for (int i = 0; i < count; ++i)
            shadow.key.push(left[static_cast<size_t>(i)], right[static_cast<size_t>(i)]);
    if (!routing.processedKey[track]) return;
    // The full key bus and its audible subset drive different follower envelopes.
    if (keyModulation)
    {
        keyModulation->observe(static_cast<int>(track), left.data(), right.data(), count);
        hostModulation.swap(keyModulation);
    }
    const juce::ScopeGuard restore{[this] { if (keyModulation) hostModulation.swap(keyModulation); }};
    const auto route = routing.keySource[track];
    const auto source = keySignal(state, latency, route);
    const auto delay = latency.input[track];
    processEffects(shadow, channel, state, left, right, count, start - delay, latency.skipped[track],
                   timeline, transportPlaying, routing, latency, track, route.track < 0 ? nullptr : &source, delay);
}
