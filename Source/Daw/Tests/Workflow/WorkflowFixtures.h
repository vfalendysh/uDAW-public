#pragma once

#include "../../Session.h"
#include <cmath>

namespace workflow_tests
{
inline constexpr double rate = 48000;

inline bool near(double actual, double expected, double tolerance = 0.0001)
{
    return std::abs(actual - expected) <= tolerance;
}

class TestInput final : public CaptureInput
{
public:
    void read(float* destination, int samples, double requestedRate) noexcept override
    {
        lastReadRate = requestedRate;
        juce::FloatVectorOperations::fill(destination, level, samples);
    }
    double delaySeconds() const noexcept override { return 0; }
    bool available() const noexcept override { return true; }
    double sampleRate() const noexcept override { return 48000; }
    double lastReadRate = 0;
    float level = 0.25f;
};

inline void tick(Session& session, juce::AudioBuffer<float>& output, int frames)
{
    session.audioDeviceIOCallbackWithContext(nullptr, 0, output.getArrayOfWritePointers(), 2, frames, {});
}

inline bool createFixture(const juce::File& file, juce::AudioFormat& format, int seconds = 1)
{
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate)
                                               .withNumChannels(1).withBitsPerSample(24));
    juce::AudioBuffer<float> samples(1, static_cast<int>(rate) * seconds);
    juce::FloatVectorOperations::fill(samples.getWritePointer(0), 0.5f, samples.getNumSamples());
    return writer && writer->writeFromAudioSampleBuffer(samples, 0, samples.getNumSamples());
}
}
