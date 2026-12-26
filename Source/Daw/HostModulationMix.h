#pragma once

#include "HostModulation.h"
#include "HostMacros.h"
#include "TempoMap.h"
#include <bitset>

namespace studio
{
class HostModulationMix
{
public:
    static constexpr int controlFrames = 128;

    void prepare(const Arrangement&, double sampleRate);
    void reset() noexcept;
    void beginBlock(int64_t rawFrame, bool timeline) noexcept;
    int limitBlock(int64_t rawFrame, int frames) const noexcept;
    bool follows(int channel) const noexcept;
    void observe(int channel, const float* left, const float* right, int count) noexcept;
    float mixerOffset(int channel, AutomationParameter parameter, int64_t frame) const;
    std::span<const HostMacroParameterOffset> device(int channel, int insert, int64_t frame,
                                                     std::span<const HostMacroParameterOffset> macros);

private:
    static constexpr size_t maxBindings = HostModulationGraph::maxSources * HostModulationSource::maxTargets;
    static constexpr size_t maxCombined = 65 * HostMacroBank::count * HostMacro::maxAssignments + maxBindings;
    struct Binding
    {
        int address = -1;
        size_t source = 0;
        const juce::String* parameter = nullptr;
        float depth = 0;
    };
    struct Follower
    {
        juce::Uuid id{juce::Uuid::null()};
        int channel = -2;
        float attackMs = 0, releaseMs = 0, attack = 0, release = 0, level = 0, held = 0;
    };
    std::span<const Binding> at(int address) const;
    float amount(const Binding&, int64_t frame) const;

    const HostModulationGraph* graph = nullptr;
    TempoMap timing{120, {}, {}};
    double rate = 48000, followerRate = 48000;
    bool anchored = false;
    int64_t lastQuantum = 0, frameBias = 0;
    std::array<Follower, HostModulationGraph::maxSources> followers;
    std::bitset<65> followerChannels;
    std::array<Binding, maxBindings> bindings;
    size_t bindingCount = 0;
    std::array<HostMacroParameterOffset, maxCombined> combined;
};
}
