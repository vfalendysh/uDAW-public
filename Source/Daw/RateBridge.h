#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

class RateReductionFilter
{
public:
    void prepare(double sourceRate, double destinationRate)
    {
        enabled = sourceRate > destinationRate;
        delay = 0;
        for (size_t i = 0; i < sections.size(); ++i)
        {
            if (enabled)
            {
                const auto q = 0.5 / std::cos((2 * i + 1) * juce::MathConstants<double>::pi / (4 * sections.size()));
                const auto coefficients = juce::IIRCoefficients::makeLowPass(sourceRate, destinationRate * 0.46, q);
                sections[i].setCoefficients(coefficients);
                const auto a1 = static_cast<double>(coefficients.coefficients[3]);
                const auto a2 = static_cast<double>(coefficients.coefficients[4]);
                delay += (1 - a2) / (1 + a1 + a2);
            }
            sections[i].reset();
        }
    }

    void reset()
    {
        for (auto& section : sections) section.reset();
    }

    void process(float* samples, int count)
    {
        if (enabled)
            for (auto& section : sections) section.processSamples(samples, count);
    }

    double lowFrequencyDelay() const { return delay; }

private:
    std::array<juce::SingleThreadedIIRFilter, 4> sections;
    double delay = 0;
    bool enabled = false;
};

// A bounded, streaming bridge between the mixer's clock and a WAV or device clock.
class RateBridge
{
public:
    static constexpr int blockSize = 512;

    void prepare(double sourceRate, double destinationRate, int outputChannels = 2)
    {
        ratio = sourceRate / destinationRate;
        source.setSize(outputChannels, static_cast<int>(std::ceil(blockSize * ratio)) + 4);
        channels = std::vector<juce::LagrangeInterpolator>(static_cast<size_t>(outputChannels));
        filters = std::vector<RateReductionFilter>(static_cast<size_t>(outputChannels));
        for (auto& filter : filters) filter.prepare(sourceRate, destinationRate);
        reset();
    }

    void reset()
    {
        phase = 1.0;
        inputPhase = 0;
        inputSamples.clear();
        for (auto& interpolator : channels) interpolator.reset();
        for (auto& filter : filters) filter.reset();
        for (auto& filter : inputFilters) filter.reset();
    }

    int inputCapacity() const { return source.getNumSamples(); }

    void prepareDeviceInputs(int inputChannels, double deviceRate, double workingRate)
    {
        deviceToWorking = deviceRate / workingRate;
        // The output interpolator can request a working frame before the
        // corresponding input arrives. Keep enough source history to stay causal.
        inputDelay = static_cast<int>(std::ceil(deviceToWorking)) + 1;
        inputHistory = 2 * inputDelay + 2;
        inputPhase = 0;
        inputSamples.setSize(inputChannels, blockSize + inputHistory);
        inputSamples.clear();
        inputFilters = std::vector<RateReductionFilter>(static_cast<size_t>(inputChannels));
        for (auto& filter : inputFilters) filter.prepare(deviceRate, workingRate);
    }

    double deviceInputLatency() const
    {
        return inputDelay + (inputFilters.empty() ? 0.0 : inputFilters.front().lowFrequencyDelay());
    }

    void convertDeviceInputs(const float* const* inputs, int inputChannels, int offset, int deviceFrames,
                             int workingFrames, juce::AudioBuffer<float>& converted, const float** pointers)
    {
        for (int channel = 0; channel < inputSamples.getNumChannels(); ++channel)
        {
            const auto* input = channel < inputChannels ? inputs[channel] : nullptr;
            auto* samples = inputSamples.getWritePointer(channel);
            auto* fresh = samples + inputHistory;
            if (input)
                juce::FloatVectorOperations::copy(fresh, input + offset, deviceFrames);
            else
                juce::FloatVectorOperations::clear(fresh, deviceFrames);
            inputFilters[static_cast<size_t>(channel)].process(fresh, deviceFrames);
            if (input)
            {
                auto* output = converted.getWritePointer(channel);
                const auto first = inputHistory - inputDelay + inputPhase;
                for (int i = 0; i < workingFrames; ++i)
                {
                    const auto at = first + i * deviceToWorking;
                    const auto before = static_cast<int>(at);
                    jassert(before >= 0 && before + 1 < inputHistory + deviceFrames);
                    const auto fraction = static_cast<float>(at - before);
                    output[i] = juce::jmap(fraction, samples[before], samples[before + 1]);
                }
            }
            if (channel < inputChannels) pointers[channel] = input ? converted.getReadPointer(channel) : nullptr;
            std::memmove(samples, samples + deviceFrames, static_cast<size_t>(inputHistory) * sizeof(float));
        }
        inputPhase += workingFrames * deviceToWorking - deviceFrames;
    }

    int latency() const
    {
        const auto filterDelay = filters.empty() ? 0.0 : filters.front().lowFrequencyDelay();
        return static_cast<int>(std::ceil((juce::LagrangeInterpolator::getBaseLatency() + filterDelay) / ratio));
    }

    template <typename Render>
    void process(float* const* destination, int count, Render&& render, bool renderEmpty = false)
    {
        jassert(count <= blockSize);
        if (count <= 0) return;
        int required = 0;
        // Match the interpolator's phase advancement, including its initial sample.
        for (int i = 0; i < count; ++i)
        {
            while (phase >= 1)
            {
                ++required;
                phase -= 1;
            }
            phase += ratio;
        }
        if (required > 0 || renderEmpty)
            render(source, required);
        for (int channel = 0; channel < source.getNumChannels(); ++channel)
        {
            auto* samples = source.getWritePointer(channel);
            filters[static_cast<size_t>(channel)].process(samples, required);
            auto* output = destination[channel] != nullptr ? destination[channel] : unused.data();
            const auto consumed = channels[static_cast<size_t>(channel)].process(ratio, samples, output, count);
            jassert(consumed == required);
            juce::ignoreUnused(consumed);
        }
    }

private:
    juce::AudioBuffer<float> source;
    std::vector<juce::LagrangeInterpolator> channels;
    std::vector<RateReductionFilter> filters;
    juce::AudioBuffer<float> inputSamples;
    std::vector<RateReductionFilter> inputFilters;
    double deviceToWorking = 1.0, inputPhase = 0;
    int inputDelay = 0, inputHistory = 0;
    std::array<float, blockSize> unused {};
    double ratio = 1.0, phase = 1.0;
};
