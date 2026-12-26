#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace studio
{
// Plays a Neural Amp Modeler (.nam) capture. A capture runs at the rate it was trained at, so other
// project rates pass through a pair of streaming resamplers.
class NamCapture
{
public:
    static constexpr int64_t maxFileBytes = 12 * 1024 * 1024;

    // Returns null and sets error when the text is not a supported mono capture.
    static std::unique_ptr<NamCapture> create(const juce::String& json, juce::String& error);
    ~NamCapture();

    // Allocates and settles the network. Call it away from the audio thread.
    void prepare(double sampleRate, int maximumFrames);
    void process(float* samples, int frames);
    int latency() const { return delay; }

private:
    struct Network;
    class Resampler;
    explicit NamCapture(std::unique_ptr<Network>);

    std::unique_ptr<Network> network;
    std::unique_ptr<Resampler> toModel, toHost;
    std::vector<float> modelInput, modelOutput, queue;
    size_t queued = 0;
    int delay = 0, capacity = 0;
    float gain = 1;
};
}
