#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <cmath>

namespace studio_tests
{
class TestDevice final : public juce::AudioIODevice
{
public:
    explicit TestDevice(double sampleRate = 48000, int outputCount = 2, int inputCount = 1,
                        const juce::String& name = "Test device")
        : AudioIODevice(name, "Test"), rate(sampleRate), inputs(inputCount)
    {
        activeOutputs.setRange(0, outputCount, true);
    }
    juce::BigInteger activeOutputs;
    juce::StringArray getOutputChannelNames() override { return {"Left", "Right"}; }
    juce::StringArray getInputChannelNames() override { return {"Input"}; }
    juce::Array<double> getAvailableSampleRates() override { return {48000}; }
    juce::Array<int> getAvailableBufferSizes() override { return {256}; }
    int getDefaultBufferSize() override { return 256; }
    juce::String open(const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start(juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return false; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 256; }
    double getCurrentSampleRate() override { return rate; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return activeOutputs; }
    juce::BigInteger getActiveInputChannels() const override
    {
        juce::BigInteger channels;
        channels.setRange(0, inputs, true);
        return channels;
    }
    int getOutputLatencyInSamples() override { return 9; }
    int getInputLatencyInSamples() override { return 7; }

private:
    double rate;
    int inputs;
};

inline constexpr int count = 4800;
inline constexpr double testRate = 48000.0;
inline constexpr int takeStart = 112;

inline bool near(float a, float b) { return std::abs(a - b) < 0.00001f; }
}
