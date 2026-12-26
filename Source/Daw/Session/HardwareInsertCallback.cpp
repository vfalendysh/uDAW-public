#include "../Session.h"
#include "../HardwareInsertEngine.h"
#include "../Mixer.h"
#include "../PluginHost.h"

namespace
{
struct HardwarePointers
{
    std::array<const float*, 2> input {};
    std::array<float*, 2> output {};

    bool set(const float* const* inputBuffer, int inputs, int firstInput,
             float* const* outputBuffer, int outputs, int firstOutput)
    {
        if (!inputBuffer || !outputBuffer || firstInput < 0 || firstInput + 1 >= inputs ||
            firstOutput < 0 || firstOutput + 1 >= outputs)
            return false;
        input = {inputBuffer[firstInput], inputBuffer[firstInput + 1]};
        output = {outputBuffer[firstOutput], outputBuffer[firstOutput + 1]};
        return input[0] && input[1] && output[0] && output[1];
    }
};
}

bool Session::processHardwareProbe(const float* const* inputs, int inputChannels,
                                  float* const* outputs, int channels, int frames)
{
    using namespace studio;
    auto& engine = *hardwareInsert;
    if (!engine.probing || frames <= 0) return false;
    int row = -1, send = -1, input = -1;
    HardwarePointers lanes;
    const auto issue = hardwareRouteStatus(state.hardwareInsert, row, send, input);
    if (issue != HardwareFault::none || playing || state.revision != engine.armedRevision ||
        !lanes.set(inputs, inputChannels, input, outputs, channels, send))
    {
        resetHardwareInsert(issue == HardwareFault::none ? HardwareFault::transport : issue);
        return false;
    }
    auto& probe = *engine.probe;
    const auto count = std::min(frames, HardwareProbe::length - probe.frames);
    for (int lane = 0; lane < 2; ++lane)
    {
        probe.returns.copyFrom(lane, probe.frames, lanes.input[static_cast<size_t>(lane)], count);
        for (int i = 0; i < count; ++i)
            lanes.output[static_cast<size_t>(lane)][i] = HardwareProbe::sample(lane, probe.frames + i);
        juce::FloatVectorOperations::clear(lanes.output[static_cast<size_t>(lane)] + count, frames - count);
    }
    probe.frames += count;
    engine.probeReady = probe.frames == HardwareProbe::length;
    engine.probing = !engine.probeReady;
    engine.packedSend.store(send, std::memory_order_relaxed);
    return true;
}

bool Session::beginHardwareInsertBlock(const float* const* inputs, int inputChannels,
                                      float* const* outputs, int channels, int frames)
{
    using namespace studio;
    auto& engine = *hardwareInsert;
    if (!engine.armed)
    {
        if (!engine.probing) engine.packedSend.store(-1, std::memory_order_relaxed);
        return false;
    }
    if (state.revision != engine.armedRevision)
    {
        resetHardwareInsert(HardwareFault::project);
        return false;
    }
    int row = -1, send = -1, input = -1;
    auto issue = hardwareRouteStatus(state.hardwareInsert, row, send, input);
    if (issue == HardwareFault::none && playing && engine.expectedFrame >= 0 && frame != engine.expectedFrame)
        issue = HardwareFault::transport;
    if (issue != HardwareFault::none)
    {
        resetHardwareInsert(issue);
        return false;
    }
    if (!playing || frames <= 0) return false;

    HardwarePointers lanes;
    if (!lanes.set(inputs, inputChannels, input, outputs, channels, send))
    {
        resetHardwareInsert(HardwareFault::device);
        return false;
    }
    const auto& list = state.hardwareInsert.profiles;
    const auto profile = std::find_if(list.begin(), list.end(), [&](const auto& entry) {
        return entry.matches(juce::roundToInt(deviceRate), engine.buffer);
    });
    if (profile == list.end() || PluginRuntime::chainLatency(state.tracks[static_cast<size_t>(row)]) +
                            profile->frames > PluginRuntime::maxChainLatency)
    {
        resetHardwareInsert(HardwareFault::project);
        return false;
    }
    auto& block = engine.block;
    block = {};
    block.track = state.hardwareInsert.track;
    block.row = row;
    block.roundTrip = profile->frames;
    block.frames = frames;
    block.warm = engine.warm;
    block.input = lanes.input;
    block.send = lanes.output;
    if (engine.printing)
    {
        block.recorded = &engine.print->samples;
        block.first = engine.printFirst;
        block.recordedFrames = &engine.printFrames;
    }
    engine.packedSend.store(send, std::memory_order_relaxed);
    mixer->setHardwareInsertBlock(&block);
    return true;
}

void Session::finishHardwareInsertBlock(int frames)
{
    using studio::HardwareFault;
    mixer->setHardwareInsertBlock(nullptr);
    auto& engine = *hardwareInsert;
    const auto& block = engine.block;
    const bool complete = engine.printing && engine.printFrames == engine.print->samples.getNumSamples();
    bool failed = block.invalid;
    for (size_t lane = 0; lane < block.send.size(); ++lane)
    {
        const bool active = block.peakSend[lane] > .001f;
        const bool response = block.peakReturn[lane] >= .00002f;
        auto& unanswered = engine.unansweredFrames[lane];
        if (block.warm == 0 && active && !response) unanswered += frames;
        else unanswered = 0;
        failed |= unanswered > deviceRate;
        if (engine.printing)
        {
            // Round-trip delay can put the response to a sparse pulse in a later,
            // otherwise silent block. Require a response only on active lanes.
            engine.sent[lane] |= active;
            engine.returned[lane] |= response;
            failed |= complete && engine.sent[lane] && !engine.returned[lane];
        }
    }
    if (failed)
    {
        for (auto* output : block.send) juce::FloatVectorOperations::clear(output, frames);
        resetHardwareInsert(HardwareFault::signal);
        return;
    }
    engine.warm = block.warm;
    engine.expectedFrame = frame;
    if (complete)
    {
        engine.printing = engine.armed = playing = false;
        engine.printReady = true;
    }
    else if (!playing)
        resetHardwareInsert(HardwareFault::transport);
}

int64_t Session::hardwarePlaybackEnd(int64_t arrangementEnd) const
{
    const auto& engine = *hardwareInsert;
    if (!engine.armed) return arrangementEnd;
    // PDC consumes actual device frames in hardware mode, including the end of the send.
    constexpr int allowance = 3 * PluginRuntime::maxChainLatency;
    if (engine.printing) return engine.printFirst + engine.print->samples.getNumSamples() + allowance;
    const auto delay = mixer->hardwareProgramLatency();
    return arrangementEnd + (delay > 0 ? delay : allowance);
}
