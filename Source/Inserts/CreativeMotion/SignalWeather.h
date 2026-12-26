#pragma once

#include "StereoHistory.h"
#include "../../Shared/Ui/EffectPresets.h"
#include <numbers>

namespace studio
{
class SignalWeather : public ParameterEffect
{
public:
    SignalWeather()
    {
        mode = options("mode", "Transmission", {"Dropouts", "Repeats", "Radio"}, 1);
        loss = amount("loss", "Loss", 0, 90, 1, 24, "%");
        packet = amount("packet", "Packet length", 8, 180, 1, 36, "ms", .6f);
        bandwidth = amount("bandwidth", "Bandwidth", 650, 16500, 1, 6100, "Hz", .5f);
        grit = amount("grit", "Grit", 0, 100, 1, 28, "%");
        mix = amount("mix", "Mix", 0, 100, 1, 67, "%");
    }

    const juce::String getName() const override { return "Signal Weather"; }
    void fillInPluginDescription(juce::PluginDescription& info) const override
    {
        info = describe("udaw.signal-weather", "Signal Weather", 396);
    }
    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
               layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    double getTailLengthSeconds() const override { return .42; }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        history.prepare(rate, .48);
        outputMix.reset(rate, .015);
        edge = pole(85.0);
        highpass = pole(250.0);
        receiverRecovery = pole(19.0);
        peakEnvelope = pole(33.0);
        transitionLength = std::max(1, juce::roundToInt(rate * .003));
        reset();
    }

    void reset() override
    {
        history.clear();
        seed = 0x1edbdc17u;
        noiseSeed = 0x9f013fb7u;
        low = {};
        bass = {};
        peak = concealment = hissBody = hissBass = 0;
        receiverGain = 1.f;
        remaining = transitionRemaining = 0;
        repeat = previousRepeat = {};
        packetIndex = 0;
        displayedPacket.store(0, std::memory_order_relaxed);
        dropped = false;
        outputMix.setCurrentAndTargetValue(mix->get() * .01f);
        for (auto& value : packets) value.store(0, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        if (audio.getNumChannels() < 2 || !history.prepared()) return;
        const juce::ScopedNoDenormals noDenormals;
        const auto values = audition.playback(*this);
        const auto style = values.get(mode);
        const auto probability = values.get(loss) * .01f;
        const auto frames = std::max(2, juce::roundToInt(values.get(packet) * rate * .001));
        const auto texture = values.get(grit) * .01f;
        const auto cutoff = std::min(static_cast<double>(values.get(bandwidth)), rate * .44);
        const auto slope = pole(cutoff);
        const auto drive = 1.f + 2.0f * texture;
        const auto volume = 1.f / (1.f + texture * .45f);
        outputMix.setTargetValue(values.get(mix) * .01f);

        const std::array channels {audio.getWritePointer(0), audio.getWritePointer(1)};
        for (int frame = 0; frame < audio.getNumSamples(); ++frame)
        {
            if (remaining == 0)
            {
                const auto variation = .82f + .36f * creative::randomUnit(seed);
                remaining = std::max(2, static_cast<int>(frames * variation));
                dropped = creative::randomUnit(seed) < probability;
                const auto captured = std::min(frames, history.ready());
                previousRepeat = repeat;
                repeat = {captured, history.wrap(history.head() - captured)};
                transitionRemaining = transitionLength;
                packets[packetIndex].store(dropped ? 2 : 1, std::memory_order_relaxed);
                packetIndex = (packetIndex + 1) % packets.size();
            }

            const std::array input {channels[0][frame], channels[1][frame]};
            peak += peakEnvelope * (std::max(std::abs(input[0]), std::abs(input[1])) - peak);
            if (style == 2)
                receiverGain += receiverRecovery * (1.f / (1.f + 2.1f * peak * texture) - receiverGain);
            concealment += edge * ((dropped ? 1.f : 0.f) - concealment);
            std::array<float, 2> concealed {};
            if (style == 1 && repeat.length > 1 && concealment > 0.0001f)
            {
                concealed = repeat.next(history, transitionLength);
                if (transitionRemaining > 0)
                {
                    const auto prior = previousRepeat.next(history, transitionLength);
                    const auto blend = 1.f - static_cast<float>(transitionRemaining) / transitionLength;
                    for (size_t side = 0; side < concealed.size(); ++side)
                        concealed[side] = std::lerp(prior[side], concealed[side], blend);
                    --transitionRemaining;
                }
            }
            if (style == 2)
                for (size_t side = 0; side < input.size(); ++side)
                    concealed[side] = input[side] * .27f;

            const auto wet = outputMix.getNextValue();
            const auto noise = 2.f * creative::randomUnit(noiseSeed) - 1.f;
            hissBody += slope * (noise - hissBody);
            hissBass += highpass * (hissBody - hissBass);
            const auto hiss = (hissBody - hissBass) * peak * texture * (.036f + .18f * concealment);
            for (size_t side = 0; side < input.size(); ++side)
            {
                const auto signal = std::lerp(input[side], concealed[side], concealment);
                low[side] += slope * (signal - low[side]);
                bass[side] += highpass * (low[side] - bass[side]);
                const auto band = style == 2 ? low[side] - bass[side] : low[side];
                const auto receiver = style == 2 ? band * receiverGain + hiss : band + hiss * concealment;
                const auto colour = std::tanh(receiver * drive) * volume;
                channels[side][frame] = std::lerp(input[side], colour, wet);
            }
            history.push(input[0], input[1]);
            --remaining;
        }
        displayedPacket.store(packetIndex, std::memory_order_relaxed);
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto display = std::make_unique<PluginGraph>("Packet history", [this](const PluginGraph::Plot& plot) {
            const auto head = displayedPacket.load(std::memory_order_relaxed);
            for (size_t i = 0; i < packets.size(); ++i)
            {
                const auto reception = packets[(head + i) % packets.size()].load(std::memory_order_relaxed);
                const auto x = (static_cast<float>(i) + .5f) / static_cast<float>(packets.size());
                const auto colour = reception == 2 ? reverbLab::amber : reverbLab::mint;
                plot.bar(x, reception == 2 ? .38f : reception == 1 ? .83f : .025f, colour.withAlpha(.78f), 7.f);
            }
        });
        auto* editor = new EffectEditor(*this, "Signal Weather",
            "Shape the grain, bandwidth, and interruptions of a failing transmission.",
            nullptr, {}, std::move(display));
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
        editor->setChoiceIcon(*mode, drawMode);
        return addEffectPresets(editor, *this, "Signal Weather presets", factory, groups, audition);
    }

private:
    struct RepeatHead
    {
        int length = 0;
        double start = 0.0, offset = 0.0;

        std::array<float, 2> next(const creative::StereoHistory& history, int transitionFrames)
        {
            if (length < 2) return {};
            auto sample = history.read(history.wrap(start + std::min(offset, length - 1.0)));
            const auto fadeLength = std::min(static_cast<double>(transitionFrames), .25 * length);
            const auto overlap = offset - (length - fadeLength);
            if (overlap > 0.0)
            {
                const auto beginning = history.read(history.wrap(start + overlap));
                const auto blend = static_cast<float>(overlap / fadeLength);
                for (size_t side = 0; side < sample.size(); ++side)
                    sample[side] = std::lerp(sample[side], beginning[side], blend);
            }
            offset += .98;
            if (offset >= length) offset -= length - fadeLength;
            return sample;
        }
    };

    static constexpr std::array groups {"Dropouts", "Repeats", "Radio"};
    static constexpr std::array factory {
        FactoryEffectPreset<6>{"Rain on the Antenna", 2, {2, 28, 45, 3750, 41, 68}},
        FactoryEffectPreset<6>{"Night Dispatcher", 2, {2, 41, 56, 2640, 51, 85}},
        FactoryEffectPreset<6>{"Submerged Receiver", 2, {2, 47, 70, 1270, 30, 82}},
        FactoryEffectPreset<6>{"Clean Blackouts", 0, {0, 29, 28, 11800, 2, 65}},
        FactoryEffectPreset<6>{"Faulty Cable", 0, {0, 55, 19, 6200, 15, 78}},
        FactoryEffectPreset<6>{"Long Outage", 0, {0, 63, 108, 5520, 33, 84}},
        FactoryEffectPreset<6>{"Snow in the Coax", 0, {0, 20, 39, 4800, 79, 48}},
        FactoryEffectPreset<6>{"Broken Conference", 1, {1, 42, 29, 3700, 32, 87}},
        FactoryEffectPreset<6>{"Falling Packets", 1, {1, 67, 60, 10100, 27, 68}},
        FactoryEffectPreset<6>{"Slurred Message", 1, {1, 32, 120, 2590, 45, 74}}
    };

    float pole(double hz) const
    {
        return static_cast<float>(-std::expm1(-2.0 * std::numbers::pi * hz / rate));
    }

    static void drawMode(juce::Graphics& g, int choice)
    {
        if (choice == 0)
        {
            g.drawLine(-10.f, -5.f, -3.f, -5.f, 1.6f);
            g.drawLine(3.f, 5.f, 10.f, 5.f, 1.6f);
        }
        else if (choice == 1)
        {
            g.drawArrow(juce::Line<float>(-10.f, -4.f, 10.f, -4.f), 1.4f, 5.f, 5.f);
            g.drawArrow(juce::Line<float>(10.f, 4.f, -10.f, 4.f), 1.4f, 5.f, 5.f);
        }
        else
        {
            g.drawLine(-7.f, 7.f, 0.f, -6.f, 1.4f);
            g.drawLine(0.f, -6.f, 7.f, 7.f, 1.4f);
            g.drawLine(-4.f, 2.f, 4.f, 2.f, 1.4f);
            g.fillEllipse(-1.5f, -9.f, 3.f, 3.f);
        }
    }

    EffectPresetAudition<6> audition;
    juce::AudioParameterChoice* mode;
    juce::AudioParameterFloat *loss, *packet, *bandwidth, *grit, *mix;
    creative::StereoHistory history;
    std::array<float, 2> low {}, bass {};
    std::array<std::atomic<int>, 32> packets {};
    std::atomic<size_t> displayedPacket {0};
    juce::SmoothedValue<float> outputMix;
    RepeatHead repeat, previousRepeat;
    double rate = 48000;
    float edge = 1, highpass = 0, receiverRecovery = 0, peakEnvelope = 0;
    float concealment = 0, peak = 0, hissBody = 0, hissBass = 0, receiverGain = 1.f;
    int remaining = 0, transitionLength = 1, transitionRemaining = 0;
    size_t packetIndex = 0;
    bool dropped = false;
    uint32_t seed = 0x1edbdc17u, noiseSeed = 0x9f013fb7u;
};
}
