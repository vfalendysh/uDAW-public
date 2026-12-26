#pragma once

#include "../../Shared/Ui/EffectPresets.h"
#include "../../Shared/Ui/PluginGraph.h"
#include <juce_dsp/juce_dsp.h>

namespace studio
{
class TruePeakLimiter : public ParameterEffect
{
public:
    static constexpr auto id = "udaw.true-peak-limiter";
    static juce::PluginDescription description() { return describe(id, "True-Peak Limiter", 331); }

    TruePeakLimiter()
    {
        input = amount("input", "Input gain", -12, 24, 0.1f, 3, "dB");
        ceiling = amount("ceiling", "True-peak ceiling", -9, -0.1f, 0.1f, -1, "dBTP");
        release = amount("release", "Release", 15, 600, 1, 95, "ms", 0.45f);
    }

    void fillInPluginDescription(juce::PluginDescription& result) const override { result = description(); }
    const juce::String getName() const override { return tr("True-Peak Limiter"); }
    double getTailLengthSeconds() const override { return 0; }

    void prepareToPlay(double sampleRate, int frames) override
    {
        capacity = std::max(1, frames);
        upsampler.initProcessing(static_cast<size_t>(capacity));
        outputMeter.initProcessing(static_cast<size_t>(capacity));
        rate = sampleRate;
        const auto delayFrames = std::max(1, juce::roundToInt(rate * 0.005));
        // Keep peaks in the detector until the delayed audio and the FIR transient have passed.
        window = static_cast<size_t>(delayFrames + juce::roundToInt(upsampler.getLatencyInSamples()));
        setLatencySamples(delayFrames);
        delay.resize(static_cast<size_t>(delayFrames));
        queue.resize(window + 2);
        reset();
    }

    void reset() override
    {
        upsampler.reset();
        outputMeter.reset();
        std::fill(delay.begin(), delay.end(), Stereo{});
        written = clock = front = used = 0;
        gain = 1;
        inputGain.reset(rate, 0.005);
        inputGain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(input->get()));
        traceHead.store(0, std::memory_order_relaxed);
        processedPeak.store(0, std::memory_order_relaxed);
        for (auto& point : history) point.store(0, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        if (delay.empty()) return;
        const juce::ScopedNoDenormals noDenormals;
        const auto values = audition.playback(*this);
        inputGain.setTargetValue(juce::Decibels::decibelsToGain(values.get(input)));
        // Slow gain changes preserve the reconstructed shape around each peak.
        const auto limit = juce::Decibels::decibelsToGain(values.get(ceiling) - 0.15f);
        const auto attack = static_cast<float>(-std::expm1(-2500.0 / rate));
        const auto recovery = static_cast<float>(-std::expm1(-1000.0 / (values.get(release) * rate)));
        const auto factor = upsampler.getOversamplingFactor();
        float reduction = 0, peak = 0;
        juce::dsp::AudioBlock<float> block(audio);
        for (int offset = 0; offset < audio.getNumSamples(); offset += capacity)
        {
            const auto count = static_cast<size_t>(std::min(capacity, audio.getNumSamples() - offset));
            auto normal = block.getSubBlock(static_cast<size_t>(offset), count);
            auto* left = normal.getChannelPointer(0);
            auto* right = normal.getChannelPointer(1);
            // The detector must reconstruct the same gain-shaped signal that enters the delay.
            for (size_t i = 0; i < count; ++i)
            {
                const auto scale = inputGain.getNextValue();
                left[i] *= scale;
                right[i] *= scale;
            }
            auto high = upsampler.processSamplesUp(normal);
            const auto* interSampleLeft = high.getChannelPointer(0);
            const auto* interSampleRight = high.getChannelPointer(1);
            for (size_t i = 0; i < count; ++i)
            {
                const Stereo sample {left[i], right[i]};
                const auto delayed = std::exchange(delay[written], sample);
                if (++written == delay.size()) written = 0;
                auto magnitude = std::max(std::abs(sample[0]), std::abs(sample[1]));
                for (auto phase = i * factor; phase < (i + 1) * factor; ++phase)
                    magnitude = std::max({magnitude, std::abs(interSampleLeft[phase]), std::abs(interSampleRight[phase])});
                const auto maximum = pushPeak(magnitude);
                const auto target = std::min(1.0f, limit / std::max(1e-12f, maximum));
                gain += (target - gain) * (target < gain ? attack : recovery);
                const auto delayedPeak = std::max(std::abs(delayed[0]), std::abs(delayed[1]));
                const auto applied = std::min(gain, limit / std::max(1e-12f, delayedPeak));
                left[i] = applied * delayed[0];
                right[i] = applied * delayed[1];
                reduction = std::max(reduction, 1.0f - applied);
                peak = std::max(peak, std::max(std::abs(left[i]), std::abs(right[i])));
            }
            const auto output = outputMeter.processSamplesUp(normal);
            for (size_t channel = 0; channel < output.getNumChannels(); ++channel)
            {
                const auto range = juce::FloatVectorOperations::findMinAndMax(output.getChannelPointer(channel),
                    static_cast<int>(output.getNumSamples()));
                peak = std::max({peak, std::abs(range.getStart()), std::abs(range.getEnd())});
            }
        }
        const auto cursor = traceHead.load(std::memory_order_relaxed);
        history[cursor].store(reduction, std::memory_order_relaxed);
        traceHead.store((cursor + 1) % history.size(), std::memory_order_release);
        processedPeak.store(std::max(peak, processedPeak.load(std::memory_order_relaxed) * 0.94f), std::memory_order_relaxed);
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto meter = std::make_unique<PluginGraph>("Gain reduction history", [this](const auto& plot) {
            const auto cursor = traceHead.load(std::memory_order_acquire);
            for (size_t i = 0; i < history.size(); ++i)
            {
                const auto cut = history[(cursor + i) % history.size()].load(std::memory_order_relaxed);
                plot.bar(static_cast<float>(i) / static_cast<float>(history.size() - 1), cut, accent, 2);
            }
            const auto gainText = juce::Decibels::gainToDecibels(processedPeak.load(std::memory_order_relaxed), -100.0f);
            auto textArea = plot.area.toNearestInt().removeFromTop(18);
            plot.graphics.setColour(reverbLab::mint);
            plot.graphics.drawText(juce::String(gainText, 1) + " dBTP", textArea, juce::Justification::centredRight);
        });
        auto* editor = new EffectEditor(*this, "True-Peak Limiter", "Limit reconstructed peaks with 4x oversampling and 5 ms lookahead.",
                                nullptr, {}, std::move(meter));
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::controlRow);
        return addEffectPresets(editor, *this, "True-Peak Limiter presets", factory, factoryGroups, audition);
    }

private:
    static constexpr std::array factoryGroups {"Peak control", "Level lift"};
    static constexpr std::array factory {
        FactoryEffectPreset<3>{"Mix Ceiling", 0, {0, -1, 120}},
        FactoryEffectPreset<3>{"Quick Catch", 0, {1, -1.5f, 45}},
        FactoryEffectPreset<3>{"Gentle Lift", 1, {3, -1, 95}},
        FactoryEffectPreset<3>{"Dense Bus", 1, {5, -1.2f, 185}},
        FactoryEffectPreset<3>{"Transparent Guard", 0, {0, -0.8f, 170}},
        FactoryEffectPreset<3>{"Fast Drum Peaks", 0, {2, -1.f, 32}},
        FactoryEffectPreset<3>{"Low-End Recovery", 0, {1, -1.f, 255}},
        FactoryEffectPreset<3>{"Broadcast Headroom", 0, {-1, -3.f, 130}},
        FactoryEffectPreset<3>{"Steady Vocal Lift", 1, {4, -1.5f, 110}},
        FactoryEffectPreset<3>{"Parallel Bus Finish", 1, {6, -2.f, 205}}
    };
    EffectPresetAudition<3> audition;
    using Stereo = std::array<float, 2>;
    struct Peak { uint64_t frame = 0; float size = 0; };

    float pushPeak(float size)
    {
        if (used != 0 && clock - queue[front].frame > window)
        {
            front = (front + 1) % queue.size();
            --used;
        }
        while (used != 0 && queue[(front + used - 1) % queue.size()].size <= size) --used;
        queue[(front + used) % queue.size()] = {clock++, size};
        ++used;
        return queue[front].size;
    }

    juce::AudioParameterFloat *input, *ceiling, *release;
    juce::SmoothedValue<float> inputGain {1};
    juce::dsp::Oversampling<float> upsampler {2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true};
    juce::dsp::Oversampling<float> outputMeter {2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true};
    std::vector<Stereo> delay;
    std::vector<Peak> queue;
    std::array<std::atomic<float>, 96> history {};
    std::atomic<size_t> traceHead {0};
    std::atomic<float> processedPeak {0};
    uint64_t clock = 0;
    size_t window = 0, written = 0, front = 0, used = 0;
    int capacity = 1;
    double rate = 48000;
    float gain = 1;
};
}
