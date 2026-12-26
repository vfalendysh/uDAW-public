#pragma once

#include "../../Shared/Dsp/DynamicsDSP.h"
#include "../../Shared/Dsp/GraphicEq.h"
#include "../../Shared/Ui/EffectEditor.h"
#include "../../Shared/Ui/PluginGraph.h"
#include <complex>
#include <juce_audio_processors/juce_audio_processors.h>

namespace studio
{
inline constexpr std::array stockIds {"udaw.gate", "udaw.compressor", "udaw.limiter",
                                       "udaw.reverb", "udaw.equalizer", "udaw.gain"};
inline constexpr std::array stockNames {"Noise Gate", "Compressor", "Limiter", "Reverb", "Graphic EQ", "Gain"};

inline juce::PluginDescription stockDescription(size_t index)
{
    juce::PluginDescription result;
    result.name = stockNames[index];
    result.descriptiveName = tr(stockNames[index]);
    result.fileOrIdentifier = stockIds[index];
    result.uniqueId = static_cast<int>(index) + 1;
    result.manufacturerName = "uDAW";
    result.pluginFormatName = "uDAW";
    result.category = tr("Built-in");
    result.numInputChannels = result.numOutputChannels = 2;
    return result;
}

class StockEffect final : public juce::AudioPluginInstance
{
public:
    explicit StockEffect(size_t index)
        : AudioPluginInstance(BusesProperties{}.withInput("Input", juce::AudioChannelSet::stereo(), true)
                                               .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          kind(index)
    {
        if (kind < DynamicsSettings::names.size())
        {
            threshold = add("threshold", "Threshold", -60, 0, kind == 2 ? -1.0f : kind == 0 ? -40.0f : -18.0f, "dB");
            release = add("release", "Release", 5, 1000, 120, "ms");
            if (kind != 2) attack = add("attack", "Attack", 1, 150, 8, "ms");
            if (kind == 1)
            {
                ratio = add("ratio", "Ratio", 1, 20, 4, ":1");
                makeup = add("makeup", "Makeup", 0, 18, 0, "dB");
            }
        }
        else if (kind == 3)
        {
            room = add("room", "Room size", 0, 100, 43, "%");
            damping = add("damping", "Damping", 0, 100, 56, "%");
            wet = add("wet", "Mix", 0, 100, 25, "%");
        }
        else if (kind == 4)
            for (size_t i = 0; i < eqGains.size(); ++i)
            {
                const auto frequency = juce::String(GraphicEq::frequencies[i]);
                eqGains[i] = add("band" + frequency, frequency + " Hz", -12, 12, 0, "dB");
            }
        else
            level = add("gain", "Gain", -24, 24, 0, "dB");
    }

    void fillInPluginDescription(juce::PluginDescription& description) const override { description = stockDescription(kind); }
    const juce::String getName() const override { return tr(stockNames[kind]); }
    void prepareToPlay(double sampleRate, int) override { rate = sampleRate; reverb.setSampleRate(rate); reset(); }
    void releaseResources() override {}
    void reset() override { dynamics = {}; reverb.reset(); eq.reset(); }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        const auto samples = audio.getNumSamples();
        if (kind < DynamicsSettings::names.size())
        {
            const auto thresholdGain = juce::Decibels::decibelsToGain(threshold->get());
            const auto reduction = ratio ? (1.0f / ratio->get() - 1) : 0.0f;
            const auto outputGain = makeup ? juce::Decibels::decibelsToGain(makeup->get()) : 1.0f;
            const auto attackSpeed = DynamicsProcessorState::coefficient(attack ? attack->get() : 1.0f, rate);
            const auto releaseSpeed = DynamicsProcessorState::coefficient(release->get(), rate);
            for (int i = 0; i < samples; ++i)
            {
                const auto peak = std::max(std::abs(left[i]), std::abs(right[i]));
                const auto gain = dynamics.gain(static_cast<DynamicsProcessor>(kind), peak, thresholdGain, reduction,
                                                outputGain, attackSpeed, releaseSpeed);
                left[i] *= gain;
                right[i] *= gain;
            }
        }
        else if (kind == 3)
        {
            juce::Reverb::Parameters params;
            params.roomSize = room->get() / 100;
            params.damping = damping->get() / 100;
            const auto mix = wet->get() / 100;
            params.wetLevel = mix / 3;
            params.dryLevel = (1 - mix) / 2;
            reverb.setParameters(params);
            reverb.processStereo(left, right, samples);
        }
        else if (kind == 4)
        {
            GraphicEq settings;
            for (size_t i = 0; i < eqGains.size(); ++i) settings.gains[i] = eqGains[i]->get();
            eq.process(settings, rate, left, right, samples);
        }
        else
            audio.applyGain(juce::Decibels::decibelsToGain(level->get()));
    }

    double getTailLengthSeconds() const override { return wet && wet->get() > 0 ? 4.0 : 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override
    {
        const auto title = kind == 3 ? "Decay preview" : kind == 4 ? "Frequency response" : "Input and output levels";
        auto graphic = std::make_unique<PluginGraph>(title, [this](const auto& plot) {
            if (kind == 3)
            {
                const auto mix = wet->get() * 0.01f;
                const auto decay = 0.24f + 0.68f * room->get() * 0.01f;
                plot.bar(0, 1 - mix, secondary);
                plot.curve([&](float time) { return mix * std::exp(-6.9f * time / decay); });
                return;
            }
            if (kind == 4)
            {
                constexpr double displayRate = 48000;
                std::array<EqCoefficients, GraphicEq::frequencies.size()> filters;
                for (size_t i = 0; i < filters.size(); ++i)
                    filters[i] = EqCoefficients::peak(displayRate, GraphicEq::frequencies[i], eqGains[i]->get());
                plot.curve([&](float x) {
                    const auto phase = -juce::MathConstants<double>::twoPi * PluginGraph::Plot::frequency(x) / displayRate;
                    const auto z = std::polar(1.0, phase);
                    double magnitude = 1;
                    for (const auto& [b0, b1, b2, a1, a2] : filters)
                        magnitude *= std::abs((b0 + b1 * z + b2 * z * z) / (1.0 + a1 * z + a2 * z * z));
                    return 0.5f + static_cast<float>(std::log10(magnitude) * 20 / 36);
                });
                return;
            }
            plot.curve([](float x) { return x; }, secondary);
            const auto corner = threshold ? threshold->get() : 0.0f;
            const auto slope = ratio ? 1.0f / ratio->get() : 1.0f;
            const auto trim = makeup ? makeup->get() : level ? level->get() : 0.0f;
            plot.curve([&](float x) {
                const auto db = x * 72 - 60;
                auto out = db + trim;
                if (kind == 0 && db < corner) out -= 60;
                if (kind == 1 && db > corner) out = corner + (db - corner) * slope + trim;
                if (kind == 2) out = std::min(db, corner);
                return (out + 60) / 72;
            });
            if (threshold) plot.marker((corner + 60) / 72, (corner + trim + 60) / 72);
        });
        return new EffectEditor(*this, stockNames[kind], "Adjust the selected insert.", nullptr, {}, std::move(graphic));
    }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& result) override
    {
        juce::MemoryOutputStream stream(result, false);
        stream.writeInt(1);
        for (const auto* parameter : getParameters()) stream.writeFloat(parameter->getValue());
    }

    void setStateInformation(const void* data, int size) override
    {
        const auto& parameters = getParameters();
        if (size != static_cast<int>((parameters.size() + 1) * sizeof(float))) return;
        juce::MemoryInputStream stream(data, static_cast<size_t>(size), false);
        if (stream.readInt() != 1) return;
        for (auto* parameter : parameters)
        {
            const auto value = stream.readFloat();
            if (std::isfinite(value)) parameter->setValueNotifyingHost(std::clamp(value, 0.0f, 1.0f));
        }
    }

private:
    juce::AudioParameterFloat* add(const juce::String& id, const juce::String& name, float minimum, float maximum,
                                   float initial, const char* unit)
    {
        auto parameter = std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, tr(name),
            juce::NormalisableRange<float>{minimum, maximum, 0.1f}, initial,
            juce::AudioParameterFloatAttributes{}.withLabel(unit));
        auto* result = parameter.get();
        addHostedParameter(std::move(parameter));
        return result;
    }

    size_t kind;
    double rate = 48000;
    DynamicsProcessorState dynamics;
    GraphicEqFilter eq;
    juce::Reverb reverb;
    juce::AudioParameterFloat* threshold = nullptr;
    juce::AudioParameterFloat* release = nullptr;
    juce::AudioParameterFloat* attack = nullptr;
    juce::AudioParameterFloat* ratio = nullptr;
    juce::AudioParameterFloat* makeup = nullptr;
    juce::AudioParameterFloat* room = nullptr;
    juce::AudioParameterFloat* damping = nullptr;
    juce::AudioParameterFloat* wet = nullptr;
    juce::AudioParameterFloat* level = nullptr;
    std::array<juce::AudioParameterFloat*, GraphicEq::frequencies.size()> eqGains {};
};
}
