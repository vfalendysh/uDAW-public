#pragma once

#include "HardwareInsert.h"
#include "OutputControl.h"
#include <atomic>
#include <memory>

struct AudioSource;

namespace studio
{
struct HardwareInsertBlock
{
    juce::Uuid track = juce::Uuid::null();
    int row = -1, roundTrip = 0, frames = 0, warm = 0;
    std::array<const float*, 2> input {};
    std::array<float*, 2> send {};
    juce::AudioBuffer<float>* recorded = nullptr;
    int64_t first = 0;
    int* recordedFrames = nullptr;
    bool invalid = false;
    std::array<float, 2> peakSend {}, peakReturn {};
    void process(float* left, float* right, int offset, int count, int64_t timelineFrame) noexcept;
};

struct HardwareInsertEngine
{
    HardwareOutputLayout inputs;
    int inputChannels = 0, buffer = 0;
    bool armed = false, probing = false, probeReady = false, printing = false;
    HardwareFault fault = HardwareFault::none;
    uint64_t armedRevision = 0;
    int64_t expectedFrame = -1;
    int warm = 0;
    std::array<int, 2> unansweredFrames {};
    std::array<bool, 2> sent {}, returned {};
    std::atomic<int> packedSend {-1};
    std::atomic<bool> interrupted {false};
    std::shared_ptr<HardwareProbe> probe;
    std::shared_ptr<AudioSource> print;
    uint64_t printRevision = 0;
    int64_t printFirst = 0;
    int printFrames = 0;
    bool printReady = false;
    HardwareInsertBlock block;
};
}
