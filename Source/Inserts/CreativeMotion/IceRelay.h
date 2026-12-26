#pragma once

#include "StereoHistory.h"
#include "../../Shared/Ui/EffectPresets.h"
#include <numbers>

namespace studio
{
class IceRelay : public ParameterEffect
{
public:
    IceRelay()
    {
        mode = options("mode", "Capture mode", {"Flow", "Freeze", "Reverse"});
        length = amount("length", "Grain length", 12, 300, 1, 95, "ms", .55f);
        density = amount("density", "Density", 3, 55, 1, 23, "Hz", .65f);
        scatter = amount("scatter", "Scatter", 0, 100, 1, 40, "%");
        pitch = amount("pitch", "Pitch", -24, 24, 1, 0, "st");
        mix = amount("mix", "Mix", 0, 100, 1, 54, "%");
    }

    const juce::String getName() const override { return "Ice Relay"; }
    void fillInPluginDescription(juce::PluginDescription& info) const override
    {
        info = describe("udaw.ice-relay", "Ice Relay", 395);
    }

    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
               layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    double getTailLengthSeconds() const override
    {
        return mode->getIndex() == 1 ? std::numeric_limits<double>::infinity() : 4.4;
    }

    void prepareToPlay(double sampleRate, int) override
    {
        rate = sampleRate;
        history.prepare(rate, 4.0);
        blend.reset(rate, .020);
        for (size_t i = 0; i < window.size(); ++i)
            window[i] = .5f - .5f * std::cos(2.f * std::numbers::pi_v<float> * static_cast<float>(i) /
                                             static_cast<float>(window.size() - 1));
        reset();
    }

    void reset() override
    {
        history.clear();
        grains = {};
        seed = 0xd795a4a1u;
        nextGrain = 0;
        blend.setCurrentAndTargetValue(mix->get() * .01f);
        for (auto& mark : marks) mark.store(-1.f, std::memory_order_relaxed);
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        if (audio.getNumChannels() < 2 || !history.prepared()) return;
        const juce::ScopedNoDenormals noDenormals;
        const auto values = audition.playback(*this);
        const auto modeIndex = values.get(mode);
        const auto frames = std::max(4, juce::roundToInt(values.get(length) * rate * .001));
        const auto ratio = std::exp2(values.get(pitch) / 12.f);
        const auto spread = values.get(scatter) * .01f;
        const auto period = std::max(1, juce::roundToInt(rate / values.get(density)));
        const auto frozen = modeIndex == 1;
        const auto backwards = modeIndex == 2;
        const auto freezeFrames = static_cast<int>(rate * .8);
        blend.setTargetValue(values.get(mix) * .01f);

        auto* left = audio.getWritePointer(0);
        auto* right = audio.getWritePointer(1);
        for (int at = 0; at < audio.getNumSamples(); ++at)
        {
            if (!frozen || history.ready() < freezeFrames) history.push(left[at], right[at]);

            if (--nextGrain <= 0)
            {
                const auto grain = std::find_if(grains.begin(), grains.end(), [](const auto& active) { return active.age == active.length; });
                const auto grainRatio = ratio * (1.f + .013f * spread * (creative::randomUnit(seed) - .5f));
                const auto availableFrames = static_cast<int>((history.ready() - 6) / grainRatio);
                const auto safeFrames = std::min(frames, availableFrames);
                if (grain != grains.end() && safeFrames > 3)
                    spawn(*grain, safeFrames, grainRatio, spread, backwards,
                          4 + static_cast<int>(std::ceil(safeFrames * grainRatio)));
                const auto variation = 1.f + .78f * (creative::randomUnit(seed) - .5f) * spread;
                nextGrain = std::max(1, static_cast<int>(period * variation));
            }

            float wetLeft = 0, wetRight = 0, total = 0;
            for (auto& grain : grains)
            {
                if (grain.age >= grain.length) continue;
                const auto sample = history.read(grain.position);
                const auto position = static_cast<float>(grain.age) * (window.size() - 1) / (grain.length - 1);
                const auto index = static_cast<size_t>(position);
                const auto amplitude = std::lerp(window[index], window[std::min(index + 1, window.size() - 1)],
                                                 position - static_cast<float>(index));
                wetLeft += sample[0] * amplitude * (1.f - .45f * grain.pan);
                wetRight += sample[1] * amplitude * (1.f + .45f * grain.pan);
                total += amplitude;
                grain.position = history.wrap(grain.position + grain.step);
                ++grain.age;
            }

            const auto coverage = std::min(1.f, total);
            const auto wet = blend.getNextValue() * coverage * (2.f - coverage);
            const auto scale = 1.f / std::max(1.f, total);
            left[at] = std::lerp(left[at], wetLeft * scale, wet);
            right[at] = std::lerp(right[at], wetRight * scale, wet);
        }
        for (size_t i = 0; i < grains.size(); ++i)
        {
            const auto& grain = grains[i];
            marks[i].store(grain.age < grain.length ? static_cast<float>(grain.age) / grain.length : -1.f,
                           std::memory_order_relaxed);
        }
    }

    juce::AudioProcessorEditor* createEditor() override
    {
        auto display = std::make_unique<PluginGraph>("Active grains", [this](const PluginGraph::Plot& plot) {
            for (size_t i = 0; i < marks.size(); ++i)
            {
                const auto position = marks[i].load(std::memory_order_relaxed);
                if (position < 0.f) continue;
                const auto band = .18f + static_cast<float>(i % 5) * .14f;
                const auto spread = std::min(.13f, position * .12f);
                plot.band(std::max(0.f, position - spread), position, reverbLab::mint);
                plot.marker(position, band, i % 3 == 0 ? reverbLab::amber : reverbLab::mint);
            }
        });
        auto* editor = new EffectEditor(*this, "Ice Relay",
            "Break live audio into drifting grains, or freeze a moment and play through it.", nullptr, {}, std::move(display));
        editor->useSpaceControlLayout(instrumentPanel::PresetPosition::screen, EffectEditor::SelectorCaptions::visible);
        editor->setChoiceIcon(*mode, drawMode);
        return addEffectPresets(editor, *this, "Ice Relay presets", factory, groups, audition);
    }

private:
    struct Grain
    {
        double position = 0, step = 1;
        int length = 0, age = 0;
        float pan = 0;
    };
    static constexpr size_t grainCount = 24;
    static constexpr std::array groups {"Granular", "Hold", "Reverse"};
    static constexpr std::array factory {
        FactoryEffectPreset<6>{"Frost Drift", 0, {0, 112, 26, 53, 0, 59}},
        FactoryEffectPreset<6>{"Splintered Chords", 0, {0, 46, 42, 73, 7, 58}},
        FactoryEffectPreset<6>{"Dust in the Chamber", 0, {0, 20, 51, 39, -12, 47}},
        FactoryEffectPreset<6>{"Slow Distant Doubles", 0, {0, 162, 19, 48, 12, 43}},
        FactoryEffectPreset<6>{"Frozen Harbor", 1, {1, 173, 20, 66, 0, 85}},
        FactoryEffectPreset<6>{"Starlit Ice", 1, {1, 83, 38, 67, 12, 76}},
        FactoryEffectPreset<6>{"Suspended Bell", 1, {1, 195, 15, 16, -7, 81}},
        FactoryEffectPreset<6>{"Backward Glass", 2, {2, 125, 29, 60, 5, 63}},
        FactoryEffectPreset<6>{"Receding Engines", 2, {2, 191, 24, 28, -12, 72}},
        FactoryEffectPreset<6>{"Reverse Sparks", 2, {2, 39, 48, 87, 19, 65}}
    };

    void spawn(Grain& grain, int frames, float ratio, float spread, bool backwards, int minimumCapture)
    {
        const auto scatterFrames = std::min(static_cast<double>(history.ready() - minimumCapture - 1), rate * 1.2 * spread);
        const auto delay = 2.0 + creative::randomUnit(seed) * scatterFrames + (backwards ? 0 : minimumCapture - 2);
        const auto pan = (2.f * creative::randomUnit(seed) - 1.f) * spread;
        grain = {history.wrap(history.head() - delay), backwards ? -ratio : ratio, frames, 0, pan};
    }

    static void drawMode(juce::Graphics& g, int choice)
    {
        if (choice == 1)
        {
            for (int i = 0; i < 3; ++i)
            {
                const auto angle = i * std::numbers::pi_v<float> / 3.f;
                const auto x = 9.f * std::cos(angle), y = 9.f * std::sin(angle);
                g.drawLine(-x, -y, x, y, 1.5f);
            }
        }
        else
        {
            const float direction = choice == 0 ? 1.f : -1.f;
            g.drawArrow(juce::Line<float>(-10.f * direction, 0.f, 10.f * direction, 0.f), 1.5f, 5.f, 5.f);
            g.fillEllipse(-7.f, -7.f, 3.f, 3.f);
            g.fillEllipse(4.f, 4.f, 3.f, 3.f);
        }
    }

    EffectPresetAudition<6> audition;
    juce::AudioParameterChoice* mode;
    juce::AudioParameterFloat *length, *density, *scatter, *pitch, *mix;
    creative::StereoHistory history;
    std::array<Grain, grainCount> grains {};
    std::array<float, 513> window {};
    std::array<std::atomic<float>, grainCount> marks {};
    juce::SmoothedValue<float> blend;
    uint32_t seed = 0xd795a4a1u;
    int nextGrain = 0;
    double rate = 48000;
};
}
