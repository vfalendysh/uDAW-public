#pragma once

#include "../../Shared/Ui/EffectEditor.h"
#include "../../Shared/Ui/PluginGraph.h"
#include <numbers>

namespace studio
{
class LiveLoopEffect final : public ParameterEffect
{
public:
    static constexpr auto id = "udaw.live-loop";
    static juce::PluginDescription description() { return describe(id, "Live Loop FX", 337); }
    void fillInPluginDescription(juce::PluginDescription& info) const override { info = description(); }
    const juce::String getName() const override { return tr("Live Loop FX"); }
    double getTailLengthSeconds() const override { return 0; }

    LiveLoopEffect()
    {
        mode = options("mode", "Loop mode", {"Repeat", "Reverse", "Freeze"});
        length = options("length", "Capture length", {"1/4 beat", "1/2 beat", "1 beat", "2 beats", "1 bar"}, 2);
        mix = amount("mix", "Loop mix", 0, 100, 1, 65, "%");
    }

    void toggleCapture() { toggleRequested.store(true, std::memory_order_relaxed); }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto display = std::make_unique<PluginGraph>("Loop capture", [this](const auto& plot) {
            const auto progress = fill.load(std::memory_order_relaxed);
            plot.curve([progress](float x) { return x <= progress ? 0.75f : 0.25f; });
        });
        return new EffectEditor(*this, "Live Loop FX", "Capture recent audio and repeat, reverse, or freeze it in time.",
                                "Capture / Release", [this] { toggleCapture(); }, std::move(display));
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        // A 12/4 bar at the project's minimum tempo lasts 24 seconds.
        history.setSize(2, static_cast<int>(std::ceil(rate * 60 * 12 / minimumTempo)));
        freeze.setSize(2, history.getNumSamples());
        reset();
    }

    void reset() override
    {
        written = writeHead = captured = captureStart = framesSinceCapture = playHead = 0;
        blend = 0;
        active = false;
        toggleRequested.store(false, std::memory_order_relaxed);
        fill.store(0, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        const auto capacity = history.getNumSamples();
        if (capacity == 0) return;
        double tempo = 120, beatsPerBar = 4;
        if (const auto* head = getPlayHead())
            if (const auto position = head->getPosition())
            {
                tempo = position->getBpm().orFallback(120.0);
                if (const auto meter = position->getTimeSignature())
                    beatsPerBar = 4.0 * meter->numerator / std::max(1, meter->denominator);
            }
        const std::array beats {0.25, 0.5, 1.0, 2.0, beatsPerBar};
        const auto requested = juce::jlimit(2, capacity,
            juce::roundToInt(rate * 60 * beats[static_cast<size_t>(length->getIndex())] / std::max(minimumTempo, tempo)));
        if (toggleRequested.exchange(false, std::memory_order_relaxed))
        {
            active = !active && written >= 2;
            if (active)
            {
                captured = std::min(written, requested);
                captureStart = (writeHead + capacity - captured) % capacity;
                framesSinceCapture = 0;
                playHead = 0;
            }
        }
        const auto kind = mode->getIndex();
        const auto span = kind == 2 ? std::min(captured, std::max(2, juce::roundToInt(rate * 0.06))) : captured;
        const auto fade = std::max(1, std::min(span / 4, juce::roundToInt(rate * 0.004)));
        const auto desired = active ? mix->get() * 0.01f : 0.0f;
        const auto smoothing = static_cast<float>(1 - std::exp(-1.0 / (rate * 0.006)));
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            blend += smoothing * (desired - blend);
            const auto frame = span > 0 ? playHead % span : 0;
            const auto read = kind == 1 ? span - 1 - frame : captured - span + frame;
            const auto edge = std::min({1.0f, frame / static_cast<float>(fade), (span - 1 - frame) / static_cast<float>(fade)});
            // Preserve each captured sample as the live history reaches it. Until then,
            // read it from history. A capture never copies an entire loop on the callback.
            const auto overwritten = framesSinceCapture - (capacity - captured);
            for (int c = 0; c < 2; ++c)
            {
                const auto dry = audio.getSample(c, i);
                if (span > 0)
                {
                    const auto loop = read < overwritten ? freeze.getSample(c, read)
                        : history.getSample(c, (captureStart + read) % capacity);
                    audio.setSample(c, i, std::lerp(dry, edge * loop, blend));
                    if (juce::isPositiveAndBelow(overwritten, captured))
                        freeze.setSample(c, overwritten, history.getSample(c, writeHead));
                }
                history.setSample(c, writeHead, dry);
            }
            framesSinceCapture = std::min(framesSinceCapture + 1, capacity);
            writeHead = (writeHead + 1) % capacity;
            written = std::min(written + 1, capacity);
            if (span > 0) playHead = (frame + 1) % span;
        }
        fill.store(active ? playHead / static_cast<float>(std::max(1, span)) :
                            std::min(1.0f, written / static_cast<float>(requested)), std::memory_order_relaxed);
    }

private:
    static constexpr double minimumTempo = 30;
    juce::AudioBuffer<float> history, freeze;
    juce::AudioParameterChoice *mode, *length;
    juce::AudioParameterFloat* mix;
    std::atomic<bool> toggleRequested {false};
    std::atomic<float> fill {0};
    double rate = 48000;
    int written = 0, writeHead = 0, captured = 0, captureStart = 0, framesSinceCapture = 0, playHead = 0;
    float blend = 0;
    bool active = false;
};
}
